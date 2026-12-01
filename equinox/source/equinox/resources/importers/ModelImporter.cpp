#include "eqnpch.h"
#include "ModelImporter.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/resources/AssetDatabase.h"
#include "equinox/resources/MetaFile.h"
#include "equinox/resources/FileSystem.h"
#include "equinox/resources/AssetSerializer.h"
#include "equinox/resources/importers/TextureResolver.h"
#include "equinox/resources/importers/ImportReport.h"
#include "equinox/renderer/material/Material.h"
#include "equinox/renderer/resources/Skeleton.h"
#include "equinox/renderer/resources/AnimationClip.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/GltfMaterial.h>
#include <cctype>
#include <fstream>
#include <queue>

namespace Equinox
{
	// --- Import Report (cleared each import, readable by editor) ---
	static ImportReport s_LastImportReport;

	ImportReport ModelImporter::GetLastImportReport()
	{
		return s_LastImportReport;
	}

	// --- Import Settings Serialization ---

	ModelImportSettings ModelImportSettings::FromJson(const nlohmann::json& j)
	{
		ModelImportSettings s;
		s.ImportNormals       = j.value("import_normals", true);
		s.ImportTangents      = j.value("import_tangents", false);
		s.OptimizeMesh        = j.value("optimize_mesh", true);
		s.ScaleFactor         = j.value("scale_factor", 1.0f);
		s.UpAxis              = j.value("up_axis", -1);
		s.BakeAxisConversion  = j.value("bake_axis_conversion", true);
		s.SkinMeshTransform   = static_cast<MeshTransformMode>(j.value("skin_mesh_transform", 0));
		return s;
	}

	nlohmann::json ModelImportSettings::ToJson() const
	{
		return {
			{ "import_normals",       ImportNormals },
			{ "import_tangents",      ImportTangents },
			{ "optimize_mesh",        OptimizeMesh },
			{ "scale_factor",         ScaleFactor },
			{ "up_axis",              UpAxis },
			{ "bake_axis_conversion", BakeAxisConversion },
			{ "skin_mesh_transform",  static_cast<int>(SkinMeshTransform) }
		};
	}

	// --- Helpers ---
	static Mat4 AxisCorrectionMatrix(const aiScene* scene)
	{
		Mat4 correction = Mat4(1.0f);

		if (scene->mMetaData)
		{
			int upAxis = 1, frontAxis = 1;
			int upSign = 1, frontSign = 1;
			bool hasUp = false, hasFront = false;

			hasUp = scene->mMetaData->Get("UpAxis", upAxis);
			hasFront = scene->mMetaData->Get("FrontAxis", frontAxis);

			if (hasUp) { upSign = upAxis >= 0 ? 1 : -1; upAxis = abs(upAxis); }
			if (hasFront) { frontSign = frontAxis >= 0 ? 1 : -1; frontAxis = abs(frontAxis); }

			if (hasUp && upAxis == 2)
			{
				correction = Math::Rotate(correction, Math::Radians(-90.0f), Vec3(1.0f, 0.0f, 0.0f));
				if (hasFront && frontAxis == 1)
				{
					correction = Math::Rotate(correction, Math::Radians(90.0f), Vec3(0.0f, 0.0f, 1.0f));
				}
			}

			if (scene->mMetaData->HasKey("AxisMode"))
			{
				int axisMode;
				if (scene->mMetaData->Get("AxisMode", axisMode))
				{
					if (axisMode == 2)
					{
						correction = Math::Scale(correction, Vec3(-1.0f, 1.0f, 1.0f));
					}
				}
			}
		}
		return correction;
	}

	static bool IsNearIdentity(const Mat4& m, float tolerance = 0.01f)
	{
		Mat4 identity(1.0f);
		float diff = 0.0f;
		for (int c = 0; c < 4; c++)
			for (int r = 0; r < 4; r++)
				diff += std::abs(m[c][r] - identity[c][r]);
		return diff <= tolerance;
	}

	// Walk the scene graph from root to the first skinned mesh node,
	// accumulating aiNode::mTransformation along the path.
	// This captures any DCC-baked rotations on mesh nodes that mOffsetMatrix
	// doesn't account for (it lives in mesh-local space).
	static Mat4 ComputeMeshSpaceCorrection(const aiScene* scene)
	{
		// Find the first mesh that has bones
		for (unsigned int mi = 0; mi < scene->mNumMeshes; ++mi)
		{
			if (!scene->mMeshes[mi]->HasBones()) continue;

			// Find which node hosts this mesh
			std::function<const aiNode*(const aiNode*, unsigned int)> FindMeshNode;
			FindMeshNode = [&](const aiNode* node, unsigned int meshIndex) -> const aiNode*
			{
				for (unsigned int i = 0; i < node->mNumMeshes; ++i)
				{
					if (node->mMeshes[i] == meshIndex) return node;
				}
				for (unsigned int i = 0; i < node->mNumChildren; ++i)
				{
					auto result = FindMeshNode(node->mChildren[i], meshIndex);
					if (result) return result;
				}
				return nullptr;
			};

			const aiNode* meshNode = FindMeshNode(scene->mRootNode, mi);
			if (!meshNode) continue;

			// Accumulate transforms from root to mesh node (inclusive)
			std::vector<const aiNode*> chain;
			const aiNode* current = meshNode;
			while (current)
			{
				chain.push_back(current);
				current = current->mParent;
			}

			Mat4 accumulated(1.0f);
			for (int i = static_cast<int>(chain.size()) - 1; i >= 0; --i)
			{
				accumulated = accumulated * AiMat4ToGLM(chain[i]->mTransformation);
			}
			return accumulated;
		}
		return Mat4(1.0f);
	}

	// --- Skeleton Extraction ---

	static bool SceneHasBones(const aiScene* scene)
	{
		for (unsigned int i = 0; i < scene->mNumMeshes; ++i)
		{
			if (scene->mMeshes[i]->HasBones())
				return true;
		}
		return false;
	}

	// Collect all bone names and inverse bind poses from all meshes
	static void CollectBoneData(const aiScene* scene,
		std::unordered_map<std::string, Mat4>& boneInvBindPoses)
	{
		for (unsigned int mi = 0; mi < scene->mNumMeshes; ++mi)
		{
			aiMesh* mesh = scene->mMeshes[mi];
			if (!mesh->HasBones()) continue;

			for (unsigned int bi = 0; bi < mesh->mNumBones; ++bi)
			{
				aiBone* bone = mesh->mBones[bi];
				std::string name = bone->mName.C_Str();
				if (boneInvBindPoses.find(name) == boneInvBindPoses.end())
				{
					boneInvBindPoses[name] = AiMat4ToGLM(bone->mOffsetMatrix);
				}
			}
		}
	}

	// BFS from root to build skeleton in topological order
	// Include nodes that are bones OR ancestors of bones
	// meshSpaceCorrection: accumulated transform from root to the skinned mesh node,
	// used to lift bone poses from mesh-local space into engine space.
	static void ExtractSkeleton(const aiScene* scene, Skeleton& skeleton,
		const Mat4& axisCorrection, const Mat4& meshSpaceCorrection)
	{
		std::unordered_map<std::string, Mat4> boneInvBindPoses;
		CollectBoneData(scene, boneInvBindPoses);

		if (boneInvBindPoses.empty()) return;

		// First pass: mark all nodes that are bones or ancestors of bones
		std::unordered_set<const aiNode*> relevantNodes;

		// Find all bone nodes and mark their ancestor chains
		std::function<const aiNode*(const aiNode*, const std::string&)> FindNode;
		FindNode = [&](const aiNode* node, const std::string& name) -> const aiNode*
		{
			if (std::string(node->mName.C_Str()) == name) return node;
			for (unsigned int i = 0; i < node->mNumChildren; ++i)
			{
				auto result = FindNode(node->mChildren[i], name);
				if (result) return result;
			}
			return nullptr;
		};

		auto MarkNodeAndAncestors = [&](const aiNode* node)
		{
			const aiNode* current = node;
			while (current)
			{
				if (relevantNodes.count(current)) break; // Already marked
				relevantNodes.insert(current);
				current = current->mParent;
			}
		};

		// Mark actual bone nodes and their ancestors
		for (const auto& [boneName, _] : boneInvBindPoses)
		{
			const aiNode* boneNode = FindNode(scene->mRootNode, boneName);
			if (!boneNode) continue;
			MarkNodeAndAncestors(boneNode);
		}

		// Mark nodes targeted by animation channels (handles $AssimpFbx$ intermediate nodes)
		for (unsigned int ai = 0; ai < scene->mNumAnimations; ++ai)
		{
			const aiAnimation* anim = scene->mAnimations[ai];
			for (unsigned int ci = 0; ci < anim->mNumChannels; ++ci)
			{
				std::string channelName = anim->mChannels[ci]->mNodeName.C_Str();
				const aiNode* channelNode = FindNode(scene->mRootNode, channelName);
				if (channelNode)
					MarkNodeAndAncestors(channelNode);
			}
		}

		// BFS to build skeleton in topological order (parents before children)
		struct QueueEntry
		{
			const aiNode* node;
			i32 parentIndex;
		};

		std::queue<QueueEntry> bfsQueue;
		bfsQueue.push({ scene->mRootNode, -1 });

		while (!bfsQueue.empty())
		{
			auto [node, parentIdx] = bfsQueue.front();
			bfsQueue.pop();

			if (!relevantNodes.count(node)) continue;

			std::string name = node->mName.C_Str();

			BoneInfo info;
			info.Name = name;
			info.ParentIndex = parentIdx;
			info.LocalBindPose = AiMat4ToGLM(node->mTransformation);

			// Apply axis correction to root node's local bind pose
			if (parentIdx == -1)
			{
				info.LocalBindPose = axisCorrection * info.LocalBindPose;
			}

			auto it = boneInvBindPoses.find(name);
			if (it != boneInvBindPoses.end())
			{
				info.InverseBindPose = it->second;
			}
			// else: structural node (armature), keep identity inverse bind pose

			i32 currentIndex = static_cast<i32>(skeleton.Bones.size());
			skeleton.BoneNameToIndex[name] = currentIndex;
			skeleton.Bones.push_back(info);

			// Enqueue children
			for (unsigned int i = 0; i < node->mNumChildren; ++i)
			{
				if (relevantNodes.count(node->mChildren[i]))
				{
					bfsQueue.push({ node->mChildren[i], currentIndex });
				}
			}
		}

		// --- Fix FBX Export Pose Issue ---
		// FBX files store the current timeline frame in mTransformation, NOT the T-pose.
		// We must reverse-engineer the true T-pose from mOffsetMatrix to fix the "double animation" glitch.

		// 1. Strip the axis correction off the root temporarily so we are in pure Assimp space
		for (auto& bone : skeleton.Bones)
		{
			if (bone.ParentIndex == -1)
			{
				bone.LocalBindPose = Math::Inverse(axisCorrection) * bone.LocalBindPose;
			}
		}

		// 2. Reconstruct true global poses from Assimp's Offset matrices
		std::vector<Mat4> trueGlobalBindPoses(skeleton.BoneCount(), Mat4(1.0f));
		for (u32 i = 0; i < skeleton.BoneCount(); ++i)
		{
			auto it = boneInvBindPoses.find(skeleton.Bones[i].Name);
			if (it != boneInvBindPoses.end())
			{
				// mOffsetMatrix transforms from Mesh-local to Bone space. Its inverse is the
				// Bone Global Transform in mesh-local space. Multiply by meshSpaceCorrection
				// to lift into engine space (matching the space where vertices are baked).
				trueGlobalBindPoses[i] = meshSpaceCorrection * Math::Inverse(it->second);
			}
			else
			{
				// Structural node (no offset matrix): fallback to the exported pose
				i32 parent = skeleton.Bones[i].ParentIndex;
				Mat4 local = skeleton.Bones[i].LocalBindPose;
				trueGlobalBindPoses[i] = (parent >= 0) ? (trueGlobalBindPoses[parent] * local) : local;
			}
		}

		// 3. Convert true global poses back to true local poses, and re-apply axis correction to root
		for (u32 i = 0; i < skeleton.BoneCount(); ++i)
		{
			i32 parent = skeleton.Bones[i].ParentIndex;
			if (parent >= 0)
			{
				skeleton.Bones[i].LocalBindPose = Math::Inverse(trueGlobalBindPoses[parent]) * trueGlobalBindPoses[i];
			}
			else
			{
				skeleton.Bones[i].LocalBindPose = axisCorrection * trueGlobalBindPoses[i];
			}
		}

		EQN_CORE_INFO("ModelImporter: Extracted skeleton with {0} bones ({1} actual bones, rest structural)",
			skeleton.BoneCount(), boneInvBindPoses.size());
	}

	// Recompute InverseBindPose from our own hierarchy to guarantee consistency.
	// Assimp's mOffsetMatrix was computed against its internal hierarchy, which may
	// differ from ours (e.g. when $AssimpFbx$ intermediate nodes are included, or
	// axis correction is applied to the root). By deriving InverseBindPose from our
	// LocalBindPose chain, we guarantee skin[i] = I at bind pose.
	static void RecomputeInverseBindPoses(Skeleton& skeleton)
	{
		u32 boneCount = skeleton.BoneCount();
		if (boneCount == 0) return;

		std::vector<Mat4> globalBindPose(boneCount);
		for (u32 i = 0; i < boneCount; i++)
		{
			i32 parent = skeleton.Bones[i].ParentIndex;
			globalBindPose[i] = (parent >= 0)
				? globalBindPose[parent] * skeleton.Bones[i].LocalBindPose
				: skeleton.Bones[i].LocalBindPose;

			skeleton.Bones[i].InverseBindPose = Math::Inverse(globalBindPose[i]);
		}
	}

	// --- Bone Weight Extraction ---

	static void ExtractBoneWeights(aiMesh* mesh, MeshData& data, const Skeleton& skeleton)
	{
		u32 vertexCount = static_cast<u32>(data.SkinnedVertices.size());

		// Temporary per-vertex bone influence counters
		std::vector<u32> influenceCount(vertexCount, 0);

		for (unsigned int bi = 0; bi < mesh->mNumBones; ++bi)
		{
			aiBone* bone = mesh->mBones[bi];
			std::string boneName = bone->mName.C_Str();
			i32 boneIndex = skeleton.FindBone(boneName);

			if (boneIndex < 0)
			{
				EQN_CORE_WARN("ModelImporter: Bone '{0}' not found in skeleton", boneName);
				continue;
			}

			for (unsigned int wi = 0; wi < bone->mNumWeights; ++wi)
			{
				u32 vertexId = bone->mWeights[wi].mVertexId;
				f32 weight = bone->mWeights[wi].mWeight;

				if (vertexId >= vertexCount || weight <= 0.0f) continue;

				u32& count = influenceCount[vertexId];
				if (count < MAX_BONES_PER_VERTEX)
				{
					data.SkinnedVertices[vertexId].BoneIDs[count] = boneIndex;
					data.SkinnedVertices[vertexId].BoneWeights[count] = weight;
					count++;
				}
			}
		}

		// Normalize weights and fix vertices with no influences
		for (u32 i = 0; i < vertexCount; ++i)
		{
			auto& sv = data.SkinnedVertices[i];

			if (influenceCount[i] == 0)
			{
				// No bone influences — bind to first bone with full weight
				sv.BoneIDs = IVec4(0, 0, 0, 0);
				sv.BoneWeights = Vec4(1.0f, 0.0f, 0.0f, 0.0f);
				continue;
			}

			// Normalize weights to sum to 1.0
			f32 total = sv.BoneWeights.x + sv.BoneWeights.y + sv.BoneWeights.z + sv.BoneWeights.w;
			if (total > 0.0f && std::abs(total - 1.0f) > 0.001f)
			{
				sv.BoneWeights /= total;
			}
		}
	}

	// --- Animation Clip Extraction ---

	static void ExtractAnimationClips(const aiScene* scene, const Skeleton& skeleton,
		std::vector<AnimationClip>& clips)
	{
		for (unsigned int ai = 0; ai < scene->mNumAnimations; ++ai)
		{
			aiAnimation* anim = scene->mAnimations[ai];

			AnimationClip clip;
			clip.Name = anim->mName.C_Str();
			if (clip.Name.empty()) clip.Name = "Animation_" + std::to_string(ai);
			clip.Duration = static_cast<f32>(anim->mDuration);
			clip.TicksPerSecond = static_cast<f32>(anim->mTicksPerSecond);
			if (clip.TicksPerSecond <= 0.0f) clip.TicksPerSecond = 25.0f;

			for (unsigned int ci = 0; ci < anim->mNumChannels; ++ci)
			{
				aiNodeAnim* channel = anim->mChannels[ci];
				std::string nodeName = channel->mNodeName.C_Str();

				i32 boneIndex = skeleton.FindBone(nodeName);
				if (boneIndex < 0)
				{
					EQN_CORE_WARN("ModelImporter: Animation channel '{}' not found in skeleton — skipping", nodeName);
					continue;
				}

				BoneTrack track;
				track.BoneIndex = boneIndex;

				// Position keyframes
				track.Positions.reserve(channel->mNumPositionKeys);
				for (unsigned int k = 0; k < channel->mNumPositionKeys; ++k)
				{
					VectorKey key;
					key.Time = static_cast<f32>(channel->mPositionKeys[k].mTime);
					key.Value = AiVec3ToGLM(channel->mPositionKeys[k].mValue);
					track.Positions.push_back(key);
				}

				// Rotation keyframes
				track.Rotations.reserve(channel->mNumRotationKeys);
				for (unsigned int k = 0; k < channel->mNumRotationKeys; ++k)
				{
					QuatKey key;
					key.Time = static_cast<f32>(channel->mRotationKeys[k].mTime);
					key.Value = AiQuatToGLM(channel->mRotationKeys[k].mValue);
					track.Rotations.push_back(key);
				}

				// Scale keyframes
				track.Scales.reserve(channel->mNumScalingKeys);
				for (unsigned int k = 0; k < channel->mNumScalingKeys; ++k)
				{
					VectorKey key;
					key.Time = static_cast<f32>(channel->mScalingKeys[k].mTime);
					key.Value = AiVec3ToGLM(channel->mScalingKeys[k].mValue);
					track.Scales.push_back(key);
				}

				clip.Tracks.push_back(std::move(track));

				// Detect root motion: root bone (index 0 or 1) has translation keyframes
				if (boneIndex <= 1 && channel->mNumPositionKeys > 1)
				{
					clip.HasRootMotion = true;
				}
			}

			clips.push_back(std::move(clip));
		}

		EQN_CORE_INFO("ModelImporter: Extracted {0} animation clips", clips.size());
	}

	// --- Mesh Processing ---

	static MeshData ProcessStaticMesh(aiMesh* mesh, const aiScene* scene, const Mat4& transform)
	{
		MeshData data;
		data.Name = mesh->mName.C_Str();
		data.MaterialIndex = mesh->mMaterialIndex;
		data.IsSkinned = false;

		data.Vertices.reserve(mesh->mNumVertices);
		for (unsigned int i = 0; i < mesh->mNumVertices; i++)
		{
			Vertex vertex;

			Vec4 pos = transform * Vec4(AiVec3ToGLM(mesh->mVertices[i]), 1.0f);
			vertex.Position = Vec3(pos);

			Mat3 normalMatrix = ConvertToNormalMatrix(transform);
			if (mesh->HasNormals())
				vertex.Normal = Math::Normalize(normalMatrix * AiVec3ToGLM(mesh->mNormals[i]));
			else
				vertex.Normal = Vec3(0.0f);

			if (mesh->mTextureCoords[0])
				vertex.TexCoord0 = Vec2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);
			else
				vertex.TexCoord0 = Vec2(0.0f);

			if (mesh->HasTangentsAndBitangents())
				vertex.Tangent = Math::Normalize(normalMatrix * AiVec3ToGLM(mesh->mTangents[i]));
			else
				vertex.Tangent = Vec3(0.0f);

			data.Vertices.push_back(vertex);
		}

		// Compute bind-pose AABB from vertex positions
		for (const auto& v : data.Vertices)
			data.BindPoseAABB.Expand(v.Position);

		for (unsigned int i = 0; i < mesh->mNumFaces; i++)
		{
			aiFace face = mesh->mFaces[i];
			for (unsigned int j = 0; j < face.mNumIndices; j++)
				data.Indices.push_back(face.mIndices[j]);
		}

		return data;
	}

	// For skinned meshes: bake mesh node transform into vertices so they match
	// the skeleton's coordinate space (InverseBindPose is recomputed from our hierarchy).
	static MeshData ProcessSkinnedMesh(aiMesh* mesh, const aiScene* scene,
		const Skeleton& skeleton, const Mat4& meshTransform)
	{
		MeshData data;
		data.Name = mesh->mName.C_Str();
		data.MaterialIndex = mesh->mMaterialIndex;
		data.IsSkinned = true;

		Mat3 normalMatrix = ConvertToNormalMatrix(meshTransform);

		data.SkinnedVertices.reserve(mesh->mNumVertices);
		for (unsigned int i = 0; i < mesh->mNumVertices; i++)
		{
			SkinnedVertex vertex;

			Vec4 pos = meshTransform * Vec4(AiVec3ToGLM(mesh->mVertices[i]), 1.0f);
			vertex.Position = Vec3(pos);

			if (mesh->HasNormals())
				vertex.Normal = Math::Normalize(normalMatrix * AiVec3ToGLM(mesh->mNormals[i]));
			else
				vertex.Normal = Vec3(0.0f);

			if (mesh->mTextureCoords[0])
				vertex.TexCoord0 = Vec2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);
			else
				vertex.TexCoord0 = Vec2(0.0f);

			if (mesh->HasTangentsAndBitangents())
				vertex.Tangent = Math::Normalize(normalMatrix * AiVec3ToGLM(mesh->mTangents[i]));
			else
				vertex.Tangent = Vec3(0.0f);

			// BoneIDs and BoneWeights initialized to defaults by SkinnedVertex constructor
			data.SkinnedVertices.push_back(vertex);
		}

		// Compute bind-pose AABB from vertex positions
		for (const auto& v : data.SkinnedVertices)
			data.BindPoseAABB.Expand(v.Position);

		// Indices
		for (unsigned int i = 0; i < mesh->mNumFaces; i++)
		{
			aiFace face = mesh->mFaces[i];
			for (unsigned int j = 0; j < face.mNumIndices; j++)
				data.Indices.push_back(face.mIndices[j]);
		}

		// Extract bone weights
		if (mesh->HasBones())
		{
			ExtractBoneWeights(mesh, data, skeleton);
		}

		return data;
	}

	// A mesh without skin weights inside an animated model (a gun parented to a hand,
	// props parented to a forearm...) used to be imported as a static mesh: it stayed at
	// its bind position while the skeleton moved. Such a mesh follows exactly one node,
	// so it is bound with a weight of 1 to the nearest node of the skeleton at or above
	// the node that carries it. Returns -1 when no such node exists; `outLocal` receives
	// the transform from that skeleton node down to `node`.
	static i32 FindRigidParentBone(const aiNode* node, const Skeleton& skeleton, Mat4& outLocal)
	{
		outLocal = Mat4(1.0f);
		for (const aiNode* current = node; current; current = current->mParent)
		{
			i32 boneIndex = skeleton.FindBone(current->mName.C_Str());
			if (boneIndex >= 0) return boneIndex;

			outLocal = AiMat4ToGLM(current->mTransformation) * outLocal;
		}
		return -1;
	}

	static void ProcessNode(aiNode* node, const aiScene* scene, const Mat4& parentTransform,
		std::vector<MeshData>& outMeshes, bool isSkinned, const Skeleton& skeleton)
	{
		Mat4 transform = parentTransform * AiMat4ToGLM(node->mTransformation);

		for (unsigned int i = 0; i < node->mNumMeshes; i++)
		{
			aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];

			if (isSkinned && mesh->HasBones())
			{
				outMeshes.push_back(ProcessSkinnedMesh(mesh, scene, skeleton, transform));
				continue;
			}

			if (isSkinned)
			{
				Mat4 boneToNode(1.0f);
				i32 boneIndex = FindRigidParentBone(node, skeleton, boneToNode);
				if (boneIndex >= 0)
				{
					// InverseBindPose was recomputed from our own hierarchy, so its inverse is
					// the bind pose of the bone in the space the skinned vertices are baked in.
					// Baking the mesh there makes the skin matrix the identity at bind pose.
					Mat4 meshTransform = Math::Inverse(skeleton.Bones[boneIndex].InverseBindPose) * boneToNode;

					MeshData data = ProcessSkinnedMesh(mesh, scene, skeleton, meshTransform);
					for (auto& vertex : data.SkinnedVertices)
					{
						vertex.BoneIDs = IVec4(boneIndex, 0, 0, 0);
						vertex.BoneWeights = Vec4(1.0f, 0.0f, 0.0f, 0.0f);
					}
					outMeshes.push_back(std::move(data));
					continue;
				}
			}

			outMeshes.push_back(ProcessStaticMesh(mesh, scene, transform));
		}

		for (unsigned int i = 0; i < node->mNumChildren; i++)
		{
			ProcessNode(node->mChildren[i], scene, transform, outMeshes, isSkinned, skeleton);
		}
	}

	static MapType AssimpToEquinoxMapType(aiTextureType type)
	{
		switch (type)
		{
			case aiTextureType_DIFFUSE:             return MapType::Diffuse;
			case aiTextureType_BASE_COLOR:          return MapType::Diffuse;
			case aiTextureType_NORMALS:             return MapType::Normal;
			case aiTextureType_NORMAL_CAMERA:       return MapType::Normal;
			case aiTextureType_METALNESS:           return MapType::Metalness;
			case aiTextureType_DIFFUSE_ROUGHNESS:   return MapType::Roughness;
			case aiTextureType_EMISSIVE:            return MapType::Emissive;
			case aiTextureType_AMBIENT:             return MapType::Occlusion;
			default:                                return MapType::Diffuse;
		}
	}

	// --- Importer Logic ---

	// A material written by hand, found next to the model (<model dir>/materials/*.mat).
	struct ExistingMaterial
	{
		std::string Key;	// file name, normalized (see NormalizeAssetName)
		UUID Uuid;
		std::vector<std::string> Words; // words of the file name (see SplitNameWords)
	};

	// One entry per mesh ProcessNode will output, in the same order.
	struct MeshSource
	{
		unsigned int MeshIndex; // index in aiScene::mMeshes
		std::string NodeName; // name of the node that references the mesh
	};

	struct ImportContext
	{
		fs::path SourcePath;
		fs::path TextureDir;
		fs::path MaterialDir;
		const aiScene* Scene;
		std::unordered_map<std::string, UUID> TexturePathToUUID;
		std::vector<UUID> MaterialUUIDs;
		std::vector<ExistingMaterial> ExistingMaterials;
		std::vector<MeshSource> MeshSources;
	};

	// --- Link with hand-made materials ---
	//
	// The importer used to know a single place for materials: <stem>_Materials/<FBX
	// material name>.mat, which it generates itself. Materials authored by hand in
	// <model dir>/materials (M_Paint.mat, M_Glass.mat...) were never found, so every
	// re-import produced a model pointing at freshly generated default materials.
	//
	// The link is now resolved by name, in this order:
	//   1. a hand-made material named after the MESH        (porsche: node "Paint" -> M_Paint.mat)
	//   2. a hand-made material named after the FBX MATERIAL (K-2SO: material "Body" -> M_K2SOBody.mat)
	//   3. a hand-made material sharing a word with the mesh, then with the FBX material
	//      (angel: node "hand1:arm_mesh" -> M_AngelArm.mat)
	//   4. the only hand-made material of the folder, when there is exactly one
	//      (Rat: 3 meshes, 3 FBX materials, one M_Rat.mat)
	//   5. the generated material in <stem>_Materials        (previous behaviour)

	// "M_Lights-Refract 01" -> "lightsrefract01": lower case, letters and digits only.
	static std::string NormalizeAssetName(const std::string& name)
	{
		std::string out;
		out.reserve(name.size());
		for (char c : name)
		{
			unsigned char uc = static_cast<unsigned char>(c);
			if (std::isalnum(uc)) out.push_back(static_cast<char>(std::tolower(uc)));
		}
		return out;
	}

	// Comparison key of a material, mesh or node name: the usual "M_" / "MAT_" prefix is
	// dropped, then the name is normalized. "M_Paint", "Paint" and "MAT_paint" give "paint".
	static std::string MaterialKey(const std::string& name)
	{
		auto Is = [&name](size_t i, char lower) { return std::tolower(static_cast<unsigned char>(name[i])) == lower; };

		size_t start = 0;
		if (name.size() > 2 && Is(0, 'm') && name[1] == '_')
			start = 2;
		else if (name.size() > 4 && Is(0, 'm') && Is(1, 'a') && Is(2, 't') && name[3] == '_')
			start = 4;

		return NormalizeAssetName(name.substr(start));
	}

	// Words of a name, lower case: "hand1:arm_mesh" -> {hand, arm}, "M_AngelArm" -> {angel, arm}.
	// A word ends on anything that is not a letter and on a lower -> upper change. Words
	// shorter than 3 letters are dropped, as well as words that name the kind of object.
	static std::vector<std::string> SplitNameWords(const std::string& name)
	{
		static const char* k_Ignored[] = { "mat", "material", "mesh", "model", "geo", "shape", "default" };

		std::vector<std::string> words;
		std::string word;

		auto Flush = [&words, &word]()
		{
			bool keep = word.size() >= 3;
			for (const char* ignored : k_Ignored)
			{
				if (word == ignored) keep = false;
			}
			if (keep && std::find(words.begin(), words.end(), word) == words.end())
				words.push_back(word);
			word.clear();
		};

		bool previousIsLower = false;
		for (char c : name)
		{
			unsigned char uc = static_cast<unsigned char>(c);
			if (!std::isalpha(uc))
			{
				Flush();
				previousIsLower = false;
				continue;
			}

			if (previousIsLower && std::isupper(uc)) Flush();

			word.push_back(static_cast<char>(std::tolower(uc)));
			previousIsLower = std::islower(uc) != 0;
		}
		Flush();

		return words;
	}

	static void CollectExistingMaterials(ImportContext& ctx)
	{
		ctx.ExistingMaterials.clear();

		std::error_code ec;
		fs::path dir = ctx.SourcePath.parent_path() / "materials";
		if (!fs::is_directory(dir, ec)) return;

		for (const auto& entry : fs::directory_iterator(dir, ec))
		{
			if (!entry.is_regular_file(ec)) continue;

			const fs::path path = entry.path();
			if (path.extension() != ".mat") continue;

			UUID uuid = AssetDatabase::GetUUID(path);
			if (!uuid.IsValid())
			{
				// Not registered under this exact path: the .meta next to the file is the reference.
				fs::path metaPath = path;
				metaPath += ".meta";
				MetaFile meta(UUID::Invalid());
				if (fs::exists(metaPath, ec) && meta.Load(metaPath))
					uuid = meta.GetUUID();
			}
			if (!uuid.IsValid()) continue;

			std::string key = MaterialKey(path.stem().string());
			if (key.empty()) continue;

			ctx.ExistingMaterials.push_back({ key, uuid, SplitNameWords(path.stem().string()) });
		}

		// directory_iterator has no guaranteed order: sort so that two imports give the same result
		std::sort(ctx.ExistingMaterials.begin(), ctx.ExistingMaterials.end(),
			[](const ExistingMaterial& a, const ExistingMaterial& b) { return a.Key < b.Key; });
	}

	// Returns the hand-made material whose file name matches `name`, or an invalid UUID.
	// Strongest rule first: same name (3), one name starts with the other (2), one name
	// ends with the other (1). With equal rule, the longest common part wins. Two
	// candidates that cannot be told apart give no match: a wrong link is worse than none.
	static UUID FindExistingMaterial(const ImportContext& ctx, const std::string& name)
	{
		const std::string query = MaterialKey(name);
		if (query.empty() || ctx.ExistingMaterials.empty()) return UUID::Invalid();

		auto StartsWith = [](const std::string& text, const std::string& part)
		{
			return text.size() >= part.size() && text.compare(0, part.size(), part) == 0;
		};
		auto EndsWith = [](const std::string& text, const std::string& part)
		{
			return text.size() >= part.size() && text.compare(text.size() - part.size(), part.size(), part) == 0;
		};

		int bestRank = 0;
		size_t bestOverlap = 0;
		bool ambiguous = false;
		UUID best = UUID::Invalid();

		for (const auto& candidate : ctx.ExistingMaterials)
		{
			const std::string& key = candidate.Key;
			const size_t overlap = (query.size() < key.size()) ? query.size() : key.size();

			int rank = 0;
			if (query == key)
				rank = 3;
			else if (overlap >= 3 && (StartsWith(query, key) || StartsWith(key, query)))
				rank = 2;
			else if (overlap >= 3 && (EndsWith(query, key) || EndsWith(key, query)))
				rank = 1;

			if (rank == 0) continue;

			if (rank > bestRank || (rank == bestRank && overlap > bestOverlap))
			{
				bestRank = rank;
				bestOverlap = overlap;
				best = candidate.Uuid;
				ambiguous = false;
			}
			else if (rank == bestRank && overlap == bestOverlap)
			{
				ambiguous = true;
			}
		}

		return ambiguous ? UUID::Invalid() : best;
	}

	// Second chance when no whole name matches: the material that shares the most words
	// with `name` ("hand1:arm_mesh" and "M_AngelArm" share "arm"). A tie gives no match.
	static UUID FindExistingMaterialByWords(const ImportContext& ctx, const std::string& name)
	{
		const std::vector<std::string> words = SplitNameWords(name);
		if (words.empty()) return UUID::Invalid();

		size_t bestShared = 0;
		bool ambiguous = false;
		UUID best = UUID::Invalid();

		for (const auto& candidate : ctx.ExistingMaterials)
		{
			size_t shared = 0;
			for (const std::string& word : words)
			{
				if (std::find(candidate.Words.begin(), candidate.Words.end(), word) != candidate.Words.end())
					shared++;
			}
			if (shared == 0) continue;

			if (shared > bestShared)
			{
				bestShared = shared;
				best = candidate.Uuid;
				ambiguous = false;
			}
			else if (shared == bestShared)
			{
				ambiguous = true;
			}
		}

		return ambiguous ? UUID::Invalid() : best;
	}

	// Must visit the hierarchy exactly like ProcessNode: entry i describes modelData.Meshes[i].
	static void CollectMeshSources(const aiNode* node, std::vector<MeshSource>& out)
	{
		for (unsigned int i = 0; i < node->mNumMeshes; i++)
			out.push_back({ node->mMeshes[i], node->mName.C_Str() });

		for (unsigned int i = 0; i < node->mNumChildren; i++)
			CollectMeshSources(node->mChildren[i], out);
	}

	// The name shown in the DCC outliner is the NODE name. aiMesh::mName is the name of
	// the geometry block, which the FBX importer only replaces by the node name when it
	// is empty (Blender exports "Cube.012"-like names there). Node first, then mesh.
	//
	// Whole names are tried first (node, mesh, FBX material), then single words in the
	// same order, and last the only material of the folder when there is exactly one.
	static UUID FindExistingMaterialForMesh(const ImportContext& ctx, const std::string& nodeName,
		const std::string& meshName, const std::string& materialName)
	{
		UUID matched = FindExistingMaterial(ctx, nodeName);
		if (!matched.IsValid() && meshName != nodeName)
			matched = FindExistingMaterial(ctx, meshName);
		if (!matched.IsValid())
			matched = FindExistingMaterial(ctx, materialName);

		if (!matched.IsValid())
			matched = FindExistingMaterialByWords(ctx, nodeName);
		if (!matched.IsValid() && meshName != nodeName)
			matched = FindExistingMaterialByWords(ctx, meshName);
		if (!matched.IsValid())
			matched = FindExistingMaterialByWords(ctx, materialName);

		if (!matched.IsValid() && ctx.ExistingMaterials.size() == 1)
			matched = ctx.ExistingMaterials[0].Uuid;

		return matched;
	}

	static void ProcessTextures(ImportContext& ctx)
	{
		if (!ctx.Scene->HasTextures() && !ctx.Scene->HasMaterials()) return;

		// Ensure texture directory exists
		if (!fs::exists(ctx.TextureDir))
			fs::create_directories(ctx.TextureDir);

		// 1. Extract Embedded Textures
		for (unsigned int i = 0; i < ctx.Scene->mNumTextures; ++i)
		{
			aiTexture* texture = ctx.Scene->mTextures[i];
			std::string fileName = ctx.SourcePath.stem().string() + "_Tex_" + std::to_string(i) + ".png";

			// If hint is available, use it for extension
			if (texture->achFormatHint[0] != 0)
			{
				fileName = ctx.SourcePath.stem().string() + "_Tex_" + std::to_string(i) + "." + std::string(texture->achFormatHint);
			}

			fs::path destPath = ctx.TextureDir / fileName;

			// Write to disk if not exists
			if (!fs::exists(destPath))
			{
				if (texture->mHeight == 0)
				{
					// Compressed format (jpg/png), write directly
					std::ofstream file(destPath, std::ios::binary);
					file.write((const char*)texture->pcData, texture->mWidth);
				}
				else
				{
					// Raw ARGB8888, would need encoding (skip for now or use stbi_write)
					EQN_CORE_WARN("Raw embedded textures not fully supported yet: {0}", fileName);
					continue;
				}
			}

			// Register
			UUID uuid = AssetDatabase::GetUUID(destPath);
			if (!uuid.IsValid()) uuid = MetaFile::Create(destPath, AssetType::Texture);
			AssetDatabase::RegisterAsset(destPath, uuid, AssetType::Texture);

			// Map "*0", "*1" to this UUID
			ctx.TexturePathToUUID["*" + std::to_string(i)] = uuid;
		}
	}

	static std::string MaterialNameAt(const aiScene* scene, unsigned int index)
	{
		if (index >= scene->mNumMaterials) return std::string();

		aiString name;
		scene->mMaterials[index]->Get(AI_MATKEY_NAME, name);
		return name.C_Str();
	}

	static UUID ProcessMaterial(ImportContext& ctx, aiMaterial* aiMat, int index)
	{
		aiString name;
		aiMat->Get(AI_MATKEY_NAME, name);
		std::string matName = name.C_Str();
		if (matName.empty()) matName = "Material_" + std::to_string(index);

		// A hand-made material named after this FBX material wins over a generated one
		UUID existing = FindExistingMaterial(ctx, matName);
		if (existing.IsValid()) return existing;

		// Sanitize name
		std::replace(matName.begin(), matName.end(), ':', '_');
		std::replace(matName.begin(), matName.end(), '/', '_');
		std::replace(matName.begin(), matName.end(), '\\', '_');

		fs::path matPath = ctx.MaterialDir / (matName + ".mat");

		// Check if material already exists
		UUID matUUID = AssetDatabase::GetUUID(matPath);
		if (matUUID.IsValid()) return matUUID;

		// Create new Material
		nlohmann::json matJson;
		UUID pbrUUID = AssetDatabase::GetUUID(FileSystem::EngineAssetsPath("shaders/pbr.vert"));
		matJson["shader"] = pbrUUID.IsValid() ? pbrUUID.ToString() : "";
		matJson["render_mode"] = 0; // Opaque

		// Properties
		nlohmann::json uniforms;
		aiColor4D color;
		if (aiMat->Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS)
		{
			uniforms["u_AlbedoColor"] = { color.r, color.g, color.b, color.a };
		}
		else if (aiMat->Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS)
		{
			uniforms["u_AlbedoColor"] = { color.r, color.g, color.b, color.a };
		}

		float floatVal;
		if (aiMat->Get(AI_MATKEY_METALLIC_FACTOR, floatVal) == AI_SUCCESS) uniforms["u_Metalness"] = floatVal;
		if (aiMat->Get(AI_MATKEY_ROUGHNESS_FACTOR, floatVal) == AI_SUCCESS) uniforms["u_Roughness"] = floatVal;
		matJson["uniforms"] = uniforms;

		// Textures
		matJson["textures"] = nlohmann::json::array();

		auto TryAddTexture = [&](aiTextureType aiType, MapType equinoxType)
		{
			if (aiMat->GetTextureCount(aiType) > 0)
			{
				aiString path;
				if (aiMat->GetTexture(aiType, 0, &path) == AI_SUCCESS)
				{
					std::string pathStr = path.C_Str();
					UUID texUUID = UUID::Invalid();

					// 1. Check embedded textures ("*0", "*1", ...)
					if (ctx.TexturePathToUUID.count(pathStr))
					{
						texUUID = ctx.TexturePathToUUID[pathStr];
					}
					else
					{
						// 2. Multi-strategy filesystem search
						ResolveResult result = ResolveTexturePath(ctx.SourcePath.parent_path(), pathStr);
						if (!result.ResolvedPath.empty())
						{
							texUUID = AssetDatabase::GetUUID(result.ResolvedPath);
							if (!texUUID.IsValid())
							{
								texUUID = MetaFile::Create(result.ResolvedPath, AssetType::Texture);
								AssetDatabase::RegisterAsset(result.ResolvedPath, texUUID, AssetType::Texture);
							}
							if (result.Strategy != "direct")
							{
								EQN_CORE_INFO("ModelImporter: Found texture via '{}' strategy: {} -> {}",
									result.Strategy, pathStr, result.ResolvedPath.filename().string());
							}
						}
						else
						{
							// EQN_CORE_WARN("ModelImporter: Could not find texture '{}' for material '{}' ({})",
							//     pathStr, matName, Material::ToString(equinoxType));
							s_LastImportReport.Unresolved.push_back({
								matName, matPath, pathStr, equinoxType
							});
						}
					}

					if (texUUID.IsValid())
					{
						nlohmann::json texNode;
						texNode["type"] = (int)equinoxType;
						texNode["uuid"] = texUUID.ToString();
						texNode["uv"] = 0;
						texNode["useTexture"] = true;
						matJson["textures"].push_back(texNode);
					}
				}
			}
		};

		TryAddTexture(aiTextureType_DIFFUSE, MapType::Diffuse);
		TryAddTexture(aiTextureType_BASE_COLOR, MapType::Diffuse);
		TryAddTexture(aiTextureType_NORMALS, MapType::Normal);
		TryAddTexture(aiTextureType_METALNESS, MapType::Metalness);
		TryAddTexture(aiTextureType_DIFFUSE_ROUGHNESS, MapType::Roughness);
		TryAddTexture(aiTextureType_EMISSIVE, MapType::Emissive);

		// Save Material
		if (!fs::exists(ctx.MaterialDir)) fs::create_directories(ctx.MaterialDir);

		std::ofstream file(matPath);
		file << matJson.dump(4);
		file.close();

		// Register
		matUUID = MetaFile::Create(matPath, AssetType::Material);
		AssetDatabase::RegisterAsset(matPath, matUUID, AssetType::Material);

		return matUUID;
	}

	bool ModelImporter::Import(const std::filesystem::path& source, const std::filesystem::path& destination)
	{
		EQN_PROFILE_FUNCTION();

		// Reset import report
		s_LastImportReport.Clear();
		s_LastImportReport.ModelPath = source;

		// Load import settings from .meta file
		ModelImportSettings settings;
		{
			fs::path metaPath = source.string() + ".meta";
			MetaFile meta(UUID{});
			if (meta.Load(metaPath))
				settings = ModelImportSettings::FromJson(meta.GetTypeSettings());
		}

		// Setup Context
		ImportContext ctx;
		ctx.SourcePath = source;
		ctx.TextureDir = source.parent_path() / (source.stem().string() + "_Textures");
		ctx.MaterialDir = source.parent_path() / (source.stem().string() + "_Materials");

		Assimp::Importer importer;
		importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

		// Build Assimp post-process flags from settings
		u32 flags = aiProcess_Triangulate | aiProcess_FlipUVs
			| aiProcess_JoinIdenticalVertices | aiProcess_LimitBoneWeights;
		if (settings.ImportNormals)  flags |= aiProcess_GenSmoothNormals;
		// Tangents are part of the PBR vertex layout: without them the TBN matrix of the
		// vertex shader is undefined and every normal-mapped material breaks. Assimp only
		// computes tangents for meshes that do not already have some, so the step is always
		// requested (as before the import settings existed). settings.ImportTangents is
		// kept so existing .meta files stay readable.
		flags |= aiProcess_CalcTangentSpace;
		if (settings.OptimizeMesh)   flags |= aiProcess_OptimizeMeshes;

		const aiScene* scene = importer.ReadFile(source.string(), flags);

		if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode)
		{
			EQN_CORE_ERROR("ModelImporter: Failed to load model {0} : {1}", source.string(), importer.GetErrorString());
			return false;
		}

		ctx.Scene = scene;

		// 0. Hand-made materials stored next to the model (<model dir>/materials/*.mat)
		CollectExistingMaterials(ctx);

		// 1. Process Textures
		ProcessTextures(ctx);

		// 2. Process Materials
		// A slot needs a material of its own only if at least one of its meshes is not
		// already served by a hand-made material named after the mesh (step 5). This
		// avoids generating <stem>_Materials files nobody will use.
		ctx.MeshSources.clear();
		CollectMeshSources(scene->mRootNode, ctx.MeshSources);

		std::vector<bool> slotNeeded(scene->mNumMaterials, false);
		for (const MeshSource& meshSource : ctx.MeshSources)
		{
			const aiMesh* mesh = scene->mMeshes[meshSource.MeshIndex];
			if (mesh->mMaterialIndex >= scene->mNumMaterials) continue;
			if (!FindExistingMaterialForMesh(ctx, meshSource.NodeName, mesh->mName.C_Str(),
				MaterialNameAt(scene, mesh->mMaterialIndex)).IsValid())
				slotNeeded[mesh->mMaterialIndex] = true;
		}

		// UUID() generates a new id: unused slots must be explicitly invalid
		ctx.MaterialUUIDs.assign(scene->mNumMaterials, UUID::Invalid());
		for (unsigned int i = 0; i < scene->mNumMaterials; i++)
		{
			if (!slotNeeded[i]) continue;
			ctx.MaterialUUIDs[i] = ProcessMaterial(ctx, scene->mMaterials[i], i);
		}

		if (s_LastImportReport.HasUnresolved())
		{
			EQN_CORE_WARN("ModelImporter: {} texture(s) could not be resolved for '{}'."
				" Use the Texture Remap dialog to assign them.",
				s_LastImportReport.Unresolved.size(), source.filename().string());
		}

		// 3. Extract Skeleton (if model has bones)
		ModelAssetData modelData;
		Mat4 axisCorrection = AxisCorrectionMatrix(scene);

		// Apply scale factor to axis correction
		if (std::abs(settings.ScaleFactor - 1.0f) > 1e-4f)
			axisCorrection = Math::Scale(axisCorrection, Vec3(settings.ScaleFactor));

		bool isSkinned = SceneHasBones(scene);
		modelData.IsSkinned = isSkinned;

		if (isSkinned)
		{
			// Compute mesh-space correction based on import settings.
			// This captures DCC-baked rotations on mesh nodes that mOffsetMatrix
			// (which lives in mesh-local space) doesn't account for.
			Mat4 meshSpaceCorrection(1.0f);
			using Mode = ModelImportSettings::MeshTransformMode;
			if (settings.SkinMeshTransform == Mode::Bake)
			{
				meshSpaceCorrection = ComputeMeshSpaceCorrection(scene);
			}
			else if (settings.SkinMeshTransform == Mode::Auto)
			{
				Mat4 candidate = ComputeMeshSpaceCorrection(scene);
				if (!IsNearIdentity(candidate))
					meshSpaceCorrection = candidate;
			}
			// Mode::Identity leaves it as mat4(1.0f) — legacy behavior

			ExtractSkeleton(scene, modelData.SkeletonData, axisCorrection, meshSpaceCorrection);
			RecomputeInverseBindPoses(modelData.SkeletonData);
			ExtractAnimationClips(scene, modelData.SkeletonData, modelData.AnimationClips);
		}

		// 4. Process Geometry
		ProcessNode(scene->mRootNode, scene, axisCorrection, modelData.Meshes, isSkinned, modelData.SkeletonData);
		modelData.Materials = ctx.MaterialUUIDs;

		// 5. Per-mesh materials
		// An FBX often has fewer materials than meshes (porsche: 13 meshes, 4 materials),
		// so a material named after a mesh gets a slot of its own in the model table and
		// the mesh is redirected to it. MeshData::MaterialIndex stays the single source of
		// truth read by the editor when the model is dropped in a scene.
		for (size_t meshIdx = 0; meshIdx < modelData.Meshes.size(); meshIdx++)
		{
			MeshData& meshData = modelData.Meshes[meshIdx];
			const std::string& nodeName = (meshIdx < ctx.MeshSources.size()) ? ctx.MeshSources[meshIdx].NodeName : meshData.Name;

			UUID matched = FindExistingMaterialForMesh(ctx, nodeName, meshData.Name,
				MaterialNameAt(scene, static_cast<unsigned int>(meshData.MaterialIndex)));
			if (!matched.IsValid()) continue;

			u32 slot = static_cast<u32>(modelData.Materials.size());
			for (u32 s = 0; s < static_cast<u32>(modelData.Materials.size()); s++)
			{
				if (modelData.Materials[s] == matched)
				{
					slot = s;
					break;
				}
			}
			if (slot == static_cast<u32>(modelData.Materials.size()))
				modelData.Materials.push_back(matched);

			meshData.MaterialIndex = slot;
		}

		return AssetSerializer::SerializeModel(destination, modelData);
	}
}
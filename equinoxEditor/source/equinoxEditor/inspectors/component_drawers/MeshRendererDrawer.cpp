#include "eqnepch.h"
#include "equinoxEditor/inspectors/ComponentDrawerRegistry.h"
#include "equinoxEditor/inspectors/component_drawers/RegisterComponentDrawers.h"
#include "equinoxEditor/panels/InspectorPanel.h"
#include "equinoxEditor/Editor.h"
#include "equinoxEditor/widgets/Widgets.h"
#include "equinoxEditor/commands/Commands.h"
#include "equinoxEditor/CommandHistory.h"
#include "equinox/scene/Components.h"
#include "equinox/resources/AssetManager.h"
#include "equinox/renderer/resources/Model.h"

namespace Equinox::ComponentDrawers
{
    using namespace Component;

    void RegisterMeshRenderer()
    {
        ComponentDrawerRegistry::RegisterSimple<MeshRenderer>(
            "Mesh Renderer",
            [](Entity entity, MeshRenderer& meshRenderer)
            {
                if (UI::BeginProperties())
                {
                    Scene* scene = entity.GetScene();
                    entt::entity ent = (entt::entity)entity;

                    {
                        auto oldUUID = meshRenderer.ModelUUID;
                        if (UI::PropertyAsset("Model", meshRenderer.ModelUUID, AssetType::Model))
                        {
                            CommandHistory::Execute(std::make_unique<ComponentPropertyCommand<MeshRenderer, UUID>>(
                                "Change Model", scene, ent, &MeshRenderer::ModelUUID, oldUUID, meshRenderer.ModelUUID));
                        }
                    }

                    if (meshRenderer.ModelUUID.IsValid() && !AssetManager::IsLoaded(meshRenderer.ModelUUID) && !
                        AssetManager::IsLoading(meshRenderer.ModelUUID))
                        AssetManager::LoadAsync(meshRenderer.ModelUUID);

                    if (auto model = AssetManager::GetAsset<Model>(meshRenderer.ModelUUID))
                    {
                        int meshIndex = (int)meshRenderer.MeshIndex;
                        auto oldIndex = meshRenderer.MeshIndex;
                        if (UI::Property("Mesh Index", meshIndex, 0, (int)model->GetMeshes().size() - 1))
                        {
                            meshRenderer.MeshIndex = (u32)meshIndex;
                            CommandHistory::Execute(std::make_unique<ComponentPropertyCommand<MeshRenderer, uint32_t>>(
                                "Change Mesh Index", scene, ent, &MeshRenderer::MeshIndex, oldIndex,
                                meshRenderer.MeshIndex));
                        }
                    }

                    {
                        auto oldMatUUID = meshRenderer.MaterialUUID;
                        if (UI::PropertyAsset("Material", meshRenderer.MaterialUUID, AssetType::Material))
                        {
                            if (auto model = AssetManager::GetAsset<Model>(meshRenderer.ModelUUID))
                                model->AddMaterial(meshRenderer.MaterialUUID, meshRenderer.MeshIndex);
                            CommandHistory::Execute(std::make_unique<ComponentPropertyCommand<MeshRenderer, UUID>>(
                                "Change Material", scene, ent, &MeshRenderer::MaterialUUID, oldMatUUID,
                                meshRenderer.MaterialUUID));
                        }
                    }

                    UI::EndProperties();
                }

                // Handoff to the trailing MaterialEditor panel drawn by InspectorPanel
                // after the component loop completes.
                if (auto* insp = Editor::GetPanel<InspectorPanel>())
                    insp->SetActiveMaterial(meshRenderer.MaterialUUID);
            });
    }
}

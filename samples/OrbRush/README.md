# OrbRush

Petit jeu de plateforme 3D pour **Equinox** : ramasse les **7 orbes dorées** pour ouvrir le portail, puis entre dedans.

![Vue d'ensemble du niveau](apercu.png)

*Cette image vient d'un petit rendu logiciel écrit pour vérifier le niveau, pas d'Equinox. L'éclairage, les ombres et le bloom seront différents dans le moteur.*

Le projet propose trois parcours en boucle : **Niveau 1**, l'archipel d'origine ; **Niveau 2 – Les Marées suspendues**, une traversée en zigzag sur trois dalles de verre au-dessus d'une faille, un ferry mobile, puis un tremplin vers une terrasse hérissée de piques ; **Niveau 3 – Les Ruines astrales**, une cour-puzzle avec deux sceaux à activer, une porte vitrée, des fragments fragiles et une ascension par lanceur et ascenseur. Après la victoire, la caméra fait deux tours autour du joueur (environ 2 secondes), puis passe au niveau suivant : 1 → 2 → 3 → 1.

## Commandes

| Touche | Action |
|---|---|
| **ZQSD** ou flèches | Bouger (touches physiques : WASD en QWERTY) |
| **Espace** | Sauter (maintenir pour sauter plus haut) |
| **Maj gauche/droite** | Ruée (dash), avec recharge d'une seconde |
| **Clic droit + glisser** | Tourner la caméra ; les déplacements suivent son orientation |
| **E** | Activer un interrupteur (niveau 3) |
| **R** | Recommencer le niveau |

On écrase un ennemi en lui sautant dessus. Le toucher de côté, la lave, les piques et le vide renvoient au dernier checkpoint.

## Lancer le jeu (Windows)

Le ZIP de livraison contient aussi les sources modifiées du moteur aux chemins `equinox/...` et `equinoxEditor/...`. Décompresse **tout le contenu du ZIP à la racine du dépôt Equinox**, en conservant les dossiers et en autorisant le remplacement des fichiers existants, puis reconstruis le moteur et l'éditeur sous Windows (`scripts/setup/setup_windows.bat` ou `setup_windows_vs22.bat`, puis `scripts/build/build_windows.bat`). L'éditeur a aussi besoin de Visual Studio avec la charge « Développement Desktop en C++ », car il compile les scripts avec MSBuild. Le projet de jeu reste dans le dossier `OrbRush/`.

1. Copie le dossier `OrbRush` où tu veux, par exemple à côté de `samples/`.
2. Dans l'éditeur, ouvre `OrbRush.eqnproj` (File > Open Project, ou glisser-déposer).
3. Attends la fin de la compilation des scripts (`Hot-reload succeeded` dans la fenêtre console Windows).
4. **Ctrl+O** puis `assets/scenes/Niveau1.equinox`.
5. Ouvre le panneau **Game**. S'il est flottant ou minuscule, ancre-le à côté du panneau Scene.
6. **Play** (barre d'outils du panneau Scene). **Stop** restaure la scène.

Le moteur n'a ni texte à l'écran ni son : les orbes ramassées tournent autour du joueur, le portail grandit quand il s'ouvre, les dalles fragiles tremblent puis tombent, et les interrupteurs ouvrent la porte du niveau 3. Le clic droit maintenu permet d'orbiter autour du joueur ; ZQSD suit l'orientation de la caméra. Les messages de jeu s'affichent dans la fenêtre console Windows.

## Comment c'est fait

| Fichier (`assets/scripts/`) | Rôle |
|---|---|
| `GameManager.h` | Toute la logique : physique du joueur, ennemis, plateformes, règles, caméra |
| `Behaviours.h` | Scripts « réglages » : `PlayerController`, `CameraRig`, `MovingPlatform`, `Patrol`… |
| `Colliders.h` | `BoxCollider` et `SphereCollider` |
| `Collision.h` | Maths des collisions (réutilisable ailleurs) |

**Pourquoi un seul `GameManager` ?** Le moteur exécute les `OnUpdate` en parallèle, un job par entité. Des objets qui se liraient et se déplaceraient les uns les autres créeraient des accès concurrents. Les autres scripts ne portent donc que des valeurs, réglables dans l'Inspector.

## Modifier le niveau

Pour ajouter un objet : glisse un `.obj` de `models/` depuis le panneau Project dans la Hierarchy, règle son Transform et son matériau, puis **+ Add Script**.

| Pour obtenir… | Mesh | Scripts à ajouter |
|---|---|---|
| Sol, mur, caisse | Cube | `BoxCollider` |
| Plateforme mobile, ascenseur | Cube | `BoxCollider` + `MovingPlatform` |
| Lave, piques | Cube | `BoxCollider` + `Hazard` |
| Trampoline (à poser sur un sol) | Cylinder | `BoxCollider` + `JumpPad` |
| Orbe | Sphere | `Collectible` + `SphereCollider` |
| Ennemi | Sphere | `Patrol` + `SphereCollider` |
| Checkpoint (bas du collider au ras du sol) | au choix | `BoxCollider` + `Checkpoint` |

Le `GameManager` détecte ces objets au lancement de Play, et le portail compte les orbes tout seul. Les `.mat` `VerreBleu`, `EauClair`, `Cristal`, `VitreAmethyste` et `AmbreTransparent` utilisent le mode Transparent du moteur avec des alphas différents ; les variantes `Niveau2_*` et `Niveau3_*` donnent à chaque scène sa propre palette.

Règles à respecter :
- Le joueur, la caméra, les orbes, les ennemis et les plateformes mobiles restent **à la racine** de la Hierarchy.
- Les colliders **ignorent la rotation** : ce sont des boîtes alignées sur les axes.
- La taille d'une boîte vaut `Size × Scale` : redimensionner le cube redimensionne la collision.
- Avec les réglages par défaut, un saut monte de 1,8 m et franchit environ 4 m à plat.

Réglages utiles : vitesse, saut et gravité sur **Joueur** (`PlayerController`), recul et inclinaison sur **Camera** (`CameraRig`).

## Si quelque chose cloche

- **Play refusé** : les scripts compilent encore ou ont une erreur (voir la console).
- **Le joueur ne bouge plus après une modification de script pendant Play** : c'est prévu, fais Stop puis Play.
- **Ciel noir et ombres très sombres** : `assets/textures/environment.hdr` n'est pas chargé. Vérifie `skyboxPath` dans `editor_settings.json` (valeur par défaut : `textures/environment.hdr`).

## Régénérer le niveau

`python tools/generate_level.py` (Python 3 + numpy) recrée meshes, matériaux, ciel et les trois scènes. **Cela écrase `Niveau1.equinox`, `Niveau2.equinox`, `Niveau3.equinox` et les variantes de matériaux**, donc tes retouches faites dans l'éditeur.

## Ce qui a été vérifié, et ce qui ne l'a pas été

Les trois scènes ont des UUID d'entités uniques, des parents valides et des références modèles/matériaux vérifiées. Niveau 1 : 166 entités, Niveau 2 : 74, Niveau 3 : 64 ; chacune contient sept orbes. Le second et le troisième parcours ont été reconstruits avec une disposition propre, plutôt que de simples variantes miroir du niveau 1. Les matériaux transparents ont bien `render_mode = Transparent` et des alphas distincts ; le moteur trie maintenant les objets transparents du plus éloigné au plus proche par vue.

**Important :** les scripts des nouvelles mécaniques, le tri transparent, l'orbite souris et la transition n'ont pas été compilés sous Windows ni joués dans l'éditeur. Le ZIP livre les sources aux chemins d'origine ; reconstruis Equinox avant de tester. Pas vérifiés : compilation MSVC après remplacement, changement effectif de scène en Play, import Assimp des `.obj` et rendu Vulkan. L'image ci-dessus reste un aperçu logiciel, pas une capture du jeu dans Equinox.

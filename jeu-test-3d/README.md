# Phys3D — Jeu de test 3D (C++20 / SDL2 / OpenGL 3.3)

Petit jeu bac à sable 3D modulaire permettant de tester en temps réel le moteur physique `phys3d` situé dans `../moteur physique cpp`.

## Architecture des bibliothèques

```text
jeu-test-3d/
├── CMakeLists.txt
├── libs/
│   ├── camera/    (game::camera)   — Caméra FPS à repère Up dynamique (murs/plafonds sans gimbal lock)
│   ├── gravity/   (game::gravity)  — Zones de gravité directionnelle/scale/radiale & alignement Quat
│   ├── input/     (game::input)    — Entrées clavier ZQSD/WASD + souris relative Wayland/Hyprland
│   ├── vitals/    (game::vitals)   — Système de vie (PV, régénération, mort/respawn) & stamina
│   ├── map/       (game::map)      — Format d'arène JSON (nlohmann_json) + presets Sandbox & Gravity Cube
│   ├── renderer/  (game::renderer) — Rendu OpenGL 3.3 procédural (meshes, shaders, HUD, debug)
│   ├── player/    (game::player)   — Contrôleur joueur capsule multi-gravité, pas fixe 60 Hz
│   ├── sim/       (game::sim)      — Simulation autoritaire multi-joueurs 60 Hz 100% headless
│   ├── net/       (game::net)      — Réseau ENet (Listen Server, Client, protocole binaire, découverte LAN)
│   ├── scene/     (game::scene)    — Scène solo + rendu multijoueur interpolé (`MultiplayerView`)
│   └── editor/    (game::editor)   — Éditeur d'arènes 3D in-game avec Dear ImGui (fly-cam, gizmo RGB, JSON)
├── maps/                           — Arènes JSON sauvegardées (`sandbox.json`, `gravity_cube.json`, ...)
├── third_party/enet/               — ENet v1.3.18 (transport UDP fiable/non-fiable)
├── third_party/imgui/              — Dear ImGui v1.91.8 (SDL2 + OpenGL3)
└── app/
    └── main.cpp                    — Boucle principale SDL2/OpenGL + test headless (--test)
```

## Compilation et lancement

```bash
cmake -S jeu-test-3d -B jeu-test-3d/build -DCMAKE_BUILD_TYPE=Release
cmake --build jeu-test-3d/build -j
./jeu-test-3d/build/phys3d_game
```

## Contrôles

| Touche | Action |
|---|---|
| `ZQSD` / `WASD` / Flèches | Se déplacer |
| `Souris` | Regarder autour |
| `Espace` | Sauter |
| `Shift` | Courir |
| `Clic gauche` | Tirer une boule de canon |
| `Clic droit` | Impulsion Raycast (laser) |
| `1` / `2` / `3` | Faire apparaître une Boîte / Sphère / Capsule |
| `E` | Explosion physique (`overlapSphere`) |
| `V` | **Gravity Shift** : marcher sur le mur / plafond visé (25 stamina) |
| `X` | Réinitialiser sa gravité personnelle |
| `C` | **Grenade Vortex** : champ gravitationnel radial (6 s, 20 stamina) |
| `B` | Inverser la gravité globale de l'arène (`-Y` ↔ `+Y`) |
| `G` | Basculer gravité Terre / Lune |
| `F` | Mode Debug (wireframe + contacts + veille) |
| `F2` | Basculer **Jeu ↔ Éditeur d'arènes 3D** (Playtest immédiat) |
| `R` | Réinitialiser l'arène |
| `Tab` | Menu rapide (changer de map JSON, ouvrir l'éditeur, libérer la souris) |
| `Échap` | Quitter |

# Phys3D Arena — FPS Multijoueur LAN à Gravité Dynamique (C++20)

Jeu de tir en arène 3D multijoueur LAN construit autour d'un **moteur physique 3D C++20 maison (`phys3d`)**, avec **manipulation de la gravité** (murs, plafonds, zones de gravité, vortex), **éditeur d'arènes 3D intégré (JSON)** et **Listen Server LAN** (ENet).

**Pensé pour tourner sur les PC de l'IUT sans aucun droit `sudo` !**
Toutes les libs annexes (`ENet`, `Dear ImGui`, `nlohmann/json`, loader OpenGL 3.3 sans GLEW) sont **incluses dans le dépôt**, et `SDL2` est soit pris sur le système, soit compilé localement automatiquement par CMake (`FetchContent`).

---

## Option 1 — Lancer sur un PC de l'IUT SANS `sudo` et SANS compiler (Recommandé !)

À chaque `git push`, GitHub Actions compile automatiquement un **bundle portable Ubuntu 22.04+** (compatible Ubuntu 22.04/24.04, Debian 12+, Arch, Fedora) qui embarque `libSDL2` et les maps :

1. Sur GitHub, va dans l'onglet **Actions** → clique sur le dernier build vert **Build Portable Linux Bundle** → télécharge l'artefact **`phys3d-arena-linux`**.
2. Décompresse et lance directement :
```bash
tar -xzf phys3d-arena-linux.tar.gz
cd phys3d-arena
./play.sh
```
*(Zéro `sudo`, zéro compilation, zéro dépendance à installer !)*

---

## Option 2 — Cloner et compiler sur un PC sans `sudo`

Si le PC a déjà `g++` et `cmake` (cas de tous les PC d'IUT informatique) :

```bash
git clone <URL_DE_TON_REPO_GITHUB>
cd <NOM_DU_REPO>

cmake -S jeu-test-3d -B jeu-test-3d/build -DCMAKE_BUILD_TYPE=Release
cmake --build jeu-test-3d/build -j$(nproc)
./jeu-test-3d/build/phys3d_game
```

- **Aucun besoin de `libglew-dev` ni `nlohmann-json3-dev`** : tout est déjà dans `jeu-test-3d/third_party/` et `libs/renderer/GlLoader`.
- Si `libsdl2-dev` n'est pas installé sur le PC, CMake télécharge et compile automatiquement `SDL2` en statique dans `build/` (sans `sudo`).

### Test rapide physique + réseau local
```bash
./jeu-test-3d/build/phys3d_game --test
```
*(Doit afficher `[SmokeTest] ENet Loopback OK=YES`.)*

---

## Jouer en Multijoueur LAN (entre amis)

1. **PC Hôte** :
   - Lance `./play.sh` (ou `./jeu-test-3d/build/phys3d_game`).
   - Entre ton pseudo, choisis une arène (`gravity_cube.json`, `sandbox.json`, ou une map créée dans l'éditeur) et clique sur **Démarrer Serveur LAN (Host)**.
   - Ton IP locale s'affiche dans le menu et en haut à droite (ex. `192.168.x.x:7777`).
2. **Autres PC (Clients)** sur le même réseau local :
   - La partie apparaît automatiquement dans **Rejoindre une partie LAN** (1 clic), **ou** saisir l'IP de l'hôte dans **IP Directe** puis **Rejoindre IP**.
   - **Les maps custom sont transférées automatiquement** par le serveur en JSON à la connexion !

### Lancement rapide en ligne de commande (ex: tester à 2 sur un même PC)
```bash
# Fenêtre 1 (Host)
./jeu-test-3d/build/phys3d_game --host --name Alice

# Fenêtre 2 (Client)
./jeu-test-3d/build/phys3d_game --join 127.0.0.1 --name Bob

# Lancer directement en Solo ou dans l'Éditeur
./jeu-test-3d/build/phys3d_game --solo
./jeu-test-3d/build/phys3d_game --editor
```

---

## Contrôles

### En jeu
| Touche | Action |
|---|---|
| `ZQSD` / `WASD` | Se déplacer |
| `Souris` | Regarder autour |
| `Espace` / `Shift` | Sauter / Courir (consomme de la stamina) |
| `Clic gauche` | Tirer une boule physique |
| `Clic droit` | Tir Laser Hitscan (dégâts PvP + impulsion sur objets) |
| `E` | Explosion physique radiale |
| `V` | **Gravity Shift** : marcher sur le mur / plafond visé (25 stamina) |
| `X` | Réinitialiser sa gravité personnelle |
| `C` | **Grenade Vortex** : champ gravitationnel radial (6 s, 20 stamina) |
| `B` / `G` | Inverser la gravité globale / Basculer Terre ↔ Lune |
| `F2` | Basculer Jeu ↔ Éditeur d'arènes 3D (en Solo) |
| `F3` | Panneau Réseau & Prédiction / Simulateur de latence (Client LAN) |
| `Tab` | Menu Pause / Retour Menu Principal |

### Dans l'Éditeur d'arènes 3D (`F2`)
| Touche | Action |
|---|---|
| `ZQSD` + `Espace` / `Ctrl` | Voler librement (`Shift` = rapide) |
| `Clic droit maintenu` | Tourner la caméra |
| `Molette` | Avancer / reculer |
| `Clic gauche` | Sélectionner un objet ou glisser une **flèche RGB (X/Y/Z)** |
| `Flèches clavier` | Déplacer l'objet sélectionné (`Shift + ↑/↓` ou `PgUp/PgDn` pour la hauteur) |
| `Ctrl + D` / `Suppr` | Dupliquer / Supprimer l'objet sélectionné |
| `F2` | Playtest immédiat de l'arène |

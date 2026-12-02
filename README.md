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
| `A` (AZERTY) / `Q` (QWERTY) | **Grappin physique** : maintenir pour se balancer/tracter (`Espace` pour saut-catapulte !) |
| `1` / `2` / `3` / Molette | Changer d'arme (**Pulse Rifle** / **Rocket Launcher** à recul propulsif / **Gravity Gun**) |
| `Clic gauche` | Tirer avec l'arme active (le Gravity Gun inverse la gravité d'un ennemi ou crée un **Puits de Gravité 3s** qui dévie les projectiles !) |
| `Clic droit` / `V` | **Gravity Shift** : marcher sur le mur / plafond visé (25 stamina) |
| `C` | **Puits de Gravité (Singularité 3s)** : aspire joueurs/objets et courbe les balles/roquettes adverses |
| `X` | Réinitialiser sa gravité personnelle |
| `E` | Explosion physique radiale (fait sauter les bidons rouges & murs destructibles !) |
| `B` / `G` | Inverser la gravité globale (écrase les ennemis sous les caisses/sphères lourdes !) / Basculer Terre ↔ Lune *(cooldown global partagé de 8 s)* |
| `4` / `5` / `6` | Faire apparaître un cube / sphère / capsule dynamique (en Solo) |
| `F2` | Basculer Jeu ↔ Éditeur d'arènes 3D (en Solo) |
| `F3` | Panneau Réseau & Prédiction / Simulateur de latence (Client LAN) |
| `Tab` | Menu Pause / **Ajouter ou Retirer des Bots IA** en cours de partie |

### Modes de jeu & Nouveautés LAN
- **Deathmatch FFA** & **Patate Chaude gravitationnel (Oddball)** : porter l'orbe doré fait gagner des points, alterne entre gravité flottante et ultra-lourde, et désactive les armes (grappin toujours actif).
- **Mutateurs aléatoires à chaque manche** : *Gravité Lunaire*, *Inversion toutes les 15s*, *Balles Rebondissantes*, *Recul x3 (Rocket Jump!)*, *Grappin Infini*.
- **Objets interactifs & Arènes destructibles** : bidons explosifs rouges (réaction en chaîne), sphères d'acier et caisses lourdes (kills par écrasement lors d'inversion de gravité), murs et ponts destructibles synchronisés en réseau.
- **Drop-in / Drop-out + Bots IA + Ralenti final 3s** : rejoignez ou quittez une partie à tout moment, ajoutez/retirez des bots depuis `Tab`, et profitez d'un ralenti bullet-time (`0.22x`) sur le kill de la victoire !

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

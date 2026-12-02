# Phys3D Arena — FPS Multijoueur LAN à Gravité Dynamique (C++20)

Jeu de tir en arène 3D multijoueur LAN construit autour d'un **moteur physique 3D C++20 maison (`phys3d`)**, avec **manipulation de la gravité** (murs, plafonds, zones de gravité, vortex), **éditeur d'arènes 3D intégré (JSON)** et **Listen Server LAN** (ENet).

```text
.
├── moteur physique cpp/   # Moteur physique 3D C++20 sans dépendance externe (phys3d)
└── jeu-test-3d/           # Jeu 3D modulaire (SDL2, OpenGL 3.3, ENet, Dear ImGui)
    ├── app/               # Point d'entrée + menus Host/Join/Solo/Éditeur
    ├── libs/              # Bibliothèques statiques (camera, gravity, input, vitals, map, renderer, player, sim, net, scene, editor)
    ├── maps/              # Arènes JSON (sandbox.json, gravity_cube.json, + tes propres maps)
    └── third_party/       # ENet et Dear ImGui déjà inclus dans le dépôt (rien à télécharger)
```

> **Note OS** : actuellement prêt et testé sur **Linux** (Ubuntu, Debian, Arch, Fedora, Hyprland/Wayland/X11). *(Le portage Windows nécessitera simplement d'adapter la découverte LAN POSIX dans `LanDiscovery.cpp` vers WinSock2.)*

---

## 1. Installer les dépendances sur un autre PC (Linux)

> `ENet` et `Dear ImGui` sont **déjà vendored** dans `jeu-test-3d/third_party/`. Il suffit d'installer les bibliothèques système (compilateur C++20, CMake, SDL2, GLEW, OpenGL, nlohmann-json) :

### Ubuntu / Debian (typiquement les PC de l'IUT)
```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsdl2-dev libglew-dev libgl-dev nlohmann-json3-dev
```

### Arch Linux / Manjaro
```bash
sudo pacman -S --needed base-devel cmake pkgconf sdl2 glew mesa nlohmann-json
```

### Fedora
```bash
sudo dnf install -y gcc-c++ cmake pkgconf-pkg-config SDL2-devel glew-devel mesa-libGL-devel json-devel
```

---

## 2. Cloner, compiler et lancer

Il faut **recompiler sur chaque PC** (ne pas copier le binaire compilé d'une autre distro) :

```bash
git clone <URL_DE_TON_REPO_GITHUB>
cd <NOM_DU_REPO>

cmake -S jeu-test-3d -B jeu-test-3d/build -DCMAKE_BUILD_TYPE=Release
cmake --build jeu-test-3d/build -j$(nproc)
./jeu-test-3d/build/phys3d_game
```

### Vérifier que tout marche (test automatique physique + réseau local)
```bash
./jeu-test-3d/build/phys3d_game --test
```
*(Doit afficher `[SmokeTest] ENet Loopback OK=YES`.)*

---

## 3. Jouer en Multijoueur LAN (entre amis)

1. **PC Hôte** :
   - Lance `./jeu-test-3d/build/phys3d_game`
   - Entre ton pseudo, choisis une arène (ex. `gravity_cube.json` ou une map créée dans l'éditeur) et clique sur **Démarrer Serveur LAN (Host)**.
   - Ton IP locale s'affiche dans le menu et en haut à droite (ex. `192.168.1.42:7777`).
2. **Autres PC (Clients)** sur le même Wi-Fi / réseau local :
   - Lancent `./jeu-test-3d/build/phys3d_game`
   - La partie apparaît automatiquement dans **Rejoindre une partie LAN** (1 clic pour rejoindre), **ou** saisir l'IP locale de l'hôte dans **IP Directe** puis cliquer sur **Rejoindre IP**.
   - **Pas besoin de copier les maps custom** : le serveur envoie automatiquement le JSON de l'arène au client lors de la connexion !

### Si un ami n'arrive pas à rejoindre (Pare-feu Linux)
Ouvre les ports UDP `7777` (jeu) et `7778` (découverte LAN) sur le PC hôte :
```bash
# Ubuntu / Debian (ufw)
sudo ufw allow 7777/udp
sudo ufw allow 7778/udp

# Fedora (firewalld)
sudo firewall-cmd --add-port=7777/udp --add-port=7778/udp
```

### Lancement rapide en ligne de commande (pratique pour tester à 2 sur un seul PC)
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

## 4. Contrôles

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


# phys3d — Moteur Physique 3D en C++20

Bibliothèque physique 3D modulaire en **C++20** sans aucune dépendance externe, conçue pour être intégrée directement dans un projet graphique / moteur de jeu externe (OpenGL, Vulkan, DirectX, etc.).

## Fonctionnalités

- **Mathématiques 3D maison** (`include/phys3d/math/`) : `Vec3`, `Mat3`, `Mat4` (column-major compatible OpenGL/Vulkan), `Quat`, `Transform`, `AABB`, `Ray`.
- **Formes de collision (Colliders)** :
  - `Sphere`
  - `Box` (boîte orientée OBB avec SAT + clipping de faces Sutherland-Hodgman jusqu'à 4 points de contact)
  - `Plane` (plan statique infini)
  - `Capsule` (alignée sur l'axe Y local, idéale pour les personnages FPS/TPS)
- **Broadphase BVH dynamique** : arbre AABB dynamique auto-équilibré (SAH + AABB élargies) avec gestion dédiée des plans infinis et accélération des requêtes spatiales.
- **Dynamique des corps rigides** :
  - Corps `Static`, `Dynamic` et `Kinematic`
  - Tenseurs d'inertie analytiques exacts (sphère, boîte, capsule) + verrouillage par axe (`angularFactor`)
  - Solveur d'impulsions séquentielles avec friction de Coulomb 3D isotrope (statique + dynamique), restitution avec seuil de vitesse, warm-starting et correction de pénétration sans rebond parasite
  - Mise en veille par îlots de contact (*Island Sleeping*) et réveil automatique
  - Accumulateur à pas de temps fixe (`step(dt)`) + interpolation fluide (`interpolatedTransform(alpha)`) pour le rendu
- **Gameplay** :
  - **Raycasting** (`raycast`, `raycastAll`) et requêtes de chevauchement (`overlapSphere`, `overlapAABB`)
  - **Couches et masques de collision** sur 32 bits (`CollisionFilter`)
  - **Triggers** (`isTrigger`) et callbacks complets (`onCollisionEnter/Stay/Exit`, `onTriggerEnter/Stay/Exit`)

## Compilation et tests

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Pour exécuter la suite de tests directement ou l'exemple console :

```bash
./build/phys3d_tests
./build/phys3d_example_console
```

## Intégration dans votre projet graphique (CMake)

Dans le `CMakeLists.txt` de votre projet graphique :

```cmake
set(PHYS3D_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PHYS3D_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(chemin/vers/phys3d)

target_link_libraries(mon_jeu PRIVATE phys3d::phys3d)
```

## Exemple d'utilisation rapide

```cpp
#include <phys3d/phys3d.hpp>

using namespace phys3d;

PhysicsWorld world;

// 1. Sol statique
RigidBodyDesc ground;
ground.type = BodyType::Static;
ground.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
world.createBody(ground);

// 2. Personnage capsule (rotation bloquée pour rester droit)
RigidBodyDesc player;
player.type = BodyType::Dynamic;
player.position = {0.0f, 2.0f, 0.0f};
player.collider = Collider::makeCapsule(0.4f, 0.9f);
player.angularFactor = Vec3::zero();
BodyId playerId = world.createBody(player);

// 3. Callbacks de collision et triggers
CollisionCallbacks cb;
cb.onCollisionEnter = [](const CollisionEvent& ev) { /* ... */ };
cb.onTriggerEnter   = [](const TriggerEvent& ev)   { /* ... */ };
world.setCallbacks(cb);

// 4. Dans votre boucle de jeu (frameDt = temps écoulé depuis la frame précédente)
world.step(frameDt);
Scalar alpha = world.interpolationAlpha();

// Récupération de la matrice modèle (float[16] column-major prêt pour OpenGL/Vulkan)
const RigidBody* body = world.getBody(playerId);
Mat4 model = body->interpolatedTransform(alpha).toMat4();
// glUniformMatrix4fv(loc, 1, GL_FALSE, model.data());

// 5. Raycast (ex: détection du sol ou tir)
RaycastHit hit;
if (world.raycast(Ray(body->position(), -Vec3::unitY(), 2.0f), hit)) {
    // hit.bodyId, hit.point, hit.normal, hit.distance
}
```


// Speicherlayout, das sim.exe veröffentlicht und inspector.exe liest.
// Beide Programme binden genau diese Datei ein. Wer hier etwas ändert, erhöht kVersion.
#pragma once
#include <cstdint>

namespace sim {

constexpr wchar_t  kProcessName[] = L"sim.exe";
constexpr char     kSectionName[] = ".simblk";   // PE-Sektion, in der der Block liegt
constexpr uint32_t kMagic   = 0x314D4953;        // "SIM1"
constexpr uint32_t kVersion = 1;

constexpr uint32_t kMaxNodes    = 256;
constexpr uint32_t kMaxEntities = 16;

struct Vec3 { float x, y, z; };
struct Quat { float x, y, z, w; };

// Lokale Transformation relativ zum Elternknoten. Eltern stehen immer vor ihren Kindern.
struct Node {
    char    name[20];
    int32_t parent;      // -1 = Wurzel
    Vec3    pos;
    Quat    rot;
    Vec3    scale;
};

struct Entity {
    char     name[24];
    uint32_t firstNode;
    uint32_t nodeCount;
};

// Linkshändig, Y nach oben, Z nach vorn.
struct Camera {
    Vec3  pos;
    Quat  rot;
    float fovY;          // Radiant
};

// Sequenzsperre: seq ist ungerade, während sim.exe schreibt. Der Leser verwirft einen
// Stand, wenn seq ungerade ist oder sich während des Lesens geändert hat.
struct Block {
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t frame;
    uint32_t entityCount;
    uint32_t nodeCount;
    Camera   camera;
    uint64_t entities;   // Entity[entityCount]
    uint64_t nodes;      // Node[nodeCount]
    uint64_t truth;      // Vec3[nodeCount], von sim.exe selbst berechnete Weltpositionen
};

static_assert(sizeof(Node) == 64);
static_assert(sizeof(Entity) == 32);
static_assert(sizeof(Camera) == 32);
static_assert(sizeof(Block) == 80);

} // namespace sim

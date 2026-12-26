// Ziel: ROB RUN. Werte aus dem otae-Archiv (Build 2026-12-08).
#pragma once
#include <cstdint>

namespace off {

constexpr wchar_t kProcessName[] = L"ROB RUN.exe";
constexpr wchar_t kModuleName[]  = L"GameAssembly.dll";

constexpr uint64_t SF_WORLD_ENTITIES = 0x8247188;  // WorldEntitiesModel
constexpr uint64_t SF_CAMERA         = 0x8258130;  // BattleCameraModel

constexpr uint32_t WORLD_BATTLE_CHARS = 0x18;   // _battleCharacters (List)
constexpr uint32_t LIST_ITEMS         = 0x10;   // Il2Cpp List<T>._items
constexpr uint32_t LIST_SIZE          = 0x18;   // Il2Cpp List<T>._size

constexpr uint32_t CHAR_ID        = 0x38;
constexpr uint32_t CHAR_DATA      = 0x40;
constexpr uint32_t CHAR_REPL      = 0x60;   // -> CharacterReplicatedTransformModel
constexpr uint32_t CHAR_IS_DEAD   = 0xF0;
constexpr uint32_t REPL_POSITION  = 0x10;   // -> CharacterTransformModel
constexpr uint32_t POS_X          = 0x10;
constexpr uint32_t POS_Y          = 0x14;
constexpr uint32_t POS_Z          = 0x18;
constexpr uint32_t DATA_COMMON    = 0x20;
constexpr uint32_t COMMON_ROLE    = 0x20;

constexpr uint32_t CAM_POS = 0x10;      // float x,y,z
constexpr uint32_t CAM_ROT = 0x1C;      // Grad
constexpr float    CAM_FOV = 70.0f;     // kein Feld bekannt

constexpr uint32_t MAX_CHARS = 16;

} // namespace off

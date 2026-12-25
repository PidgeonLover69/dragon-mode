// The game functions this mod calls, by their 64-bit ids. Names, ids and argument types come from the native database by
// modpapi and contributors, licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/).
// Changed: a small part of it, turned into C++ calls.
#pragma once
#include "caller.h"

namespace CAM {
static inline int CREATE_CAMERA(Hash p0, BOOL p1) { return vh::invoke<int>(0x15B993B9A8320786ull, p0, p1); }
static inline void DESTROY_CAM(int p0, BOOL p1) { vh::invoke<void>(0x2802AEBAB1981F49ull, p0, p1); }
static inline BOOL DOES_CAM_EXIST(int p0) { return vh::invoke<BOOL>(0x89B028FBEAC52BA8ull, p0); }
static inline Vector3 GET_FINAL_RENDERED_CAM_COORD() { return vh::invoke<Vector3>(0x13D4BE90ACAD1FDAull); }
static inline Vector3 GET_GAMEPLAY_CAM_ROT(int p0) { return vh::invoke<Vector3>(0xA7D6A859FDAD2D4Aull, p0); }
static inline BOOL IS_CAM_RENDERING(int p0) { return vh::invoke<BOOL>(0x3AC92C60BBEA0759ull, p0); }
static inline BOOL IS_GAMEPLAY_CAM_RENDERING() { return vh::invoke<BOOL>(0xB7CB1BED799F158Eull); }
static inline BOOL IS_SCREEN_FADED_OUT() { return vh::invoke<BOOL>(0x20D007B80AB8D37Full); }
static inline void RENDER_SCRIPT_CAMS(BOOL p0, BOOL p1, int p2, BOOL p3, BOOL p4, int p5) { vh::invoke<void>(0x1B6BD1B0CCD7EE98ull, p0, p1, p2, p3, p4, p5); }
static inline void SET_CAM_ACTIVE(int p0, BOOL p1) { vh::invoke<void>(0x9EC7FF3778D6A435ull, p0, p1); }
static inline void SET_CAM_CONTROLS_MINI_MAP_HEADING(int p0, BOOL p1) { vh::invoke<void>(0x59FFED67E470C31Aull, p0, p1); }
static inline void SET_CAM_COORD(int p0, Vector3 p1, BOOL p2) { vh::invoke<void>(0x611B6219061182BEull, p0, p1, p2); }
static inline void SET_CAM_FOV(int p0, float p1) { vh::invoke<void>(0x77262BD6D89991A6ull, p0, p1); }
static inline void SET_CAM_NEAR_CLIP(int p0, float p1) { vh::invoke<void>(0x8D59EC9B56DBFD7Dull, p0, p1); }
static inline void SET_CAM_ROT(int p0, Vector3 p1, int p2, BOOL p3) { vh::invoke<void>(0xF52878E69C20597Eull, p0, p1, p2, p3); }
}  // namespace CAM

namespace ENTITY {
static inline BOOL HAS_COLLISION_LOADED_AROUND_ENTITY(Entity p0) { return vh::invoke<BOOL>(0xAD4630A3414E9FF6ull, p0); }
static inline BOOL DOES_ENTITY_EXIST(Entity p0) { return vh::invoke<BOOL>(0xD1F0E9882BD42914ull, p0); }
static inline void FREEZE_ENTITY_POSITION(Entity p0, BOOL p1) { vh::invoke<void>(0x294E68AB82610485ull, p0, p1); }
static inline Vector3 GET_ENTITY_COORDS(Entity p0, BOOL p1) { return vh::invoke<Vector3>(0x6C660BB25792A0F9ull, p0, p1); }
static inline float GET_ENTITY_HEADING(Entity p0) { return vh::invoke<float>(0x91D0AAF83DCF226Aull, p0); }
static inline int GET_ENTITY_HEALTH(Entity p0) { return vh::invoke<int>(0x158C3F087DC97878ull, p0); }
static inline int GET_ENTITY_MAX_HEALTH(Entity p0, BOOL p1) { return vh::invoke<int>(0x92E8F3C3EA28A89Full, p0, p1); }
static inline Hash GET_ENTITY_POPULATION_TYPE(Entity p0) { return vh::invoke<Hash>(0x492847A4521D779Dull, p0); }
static inline BOOL IS_ENTITY_ATTACHED(Entity p0) { return vh::invoke<BOOL>(0x40A63F48119529C5ull, p0); }
static inline BOOL IS_ENTITY_A_MISSION_ENTITY(Entity p0) { return vh::invoke<BOOL>(0xB24B442EEC7E6F09ull, p0); }
static inline BOOL IS_ENTITY_A_PED(Entity p0) { return vh::invoke<BOOL>(0xD225B15A307E896Eull, p0); }
static inline BOOL IS_ENTITY_A_VEHICLE(Entity p0) { return vh::invoke<BOOL>(0xA03313B33C26950Bull, p0); }
static inline BOOL IS_ENTITY_DEAD(Entity p0) { return vh::invoke<BOOL>(0x18AFB44582A4E077ull, p0); }
static inline void SET_ENTITY_ANGULAR_VELOCITY(Entity p0, Vector3 p1) { vh::invoke<void>(0x6C024422F1CAC1EAull, p0, p1); }
static inline void SET_ENTITY_COLLISION(Entity p0, BOOL p1, BOOL p2, BOOL p3) { vh::invoke<void>(0xF6BAC47309907DF6ull, p0, p1, p2, p3); }
static inline void SET_ENTITY_COORDS(Entity p0, Vector3 p1, BOOL p2, BOOL p3, BOOL p4, BOOL p5, float p6) { vh::invoke<void>(0xF9F5FD94F97BC258ull, p0, p1, p2, p3, p4, p5, p6); }
static inline void SET_ENTITY_COORDS_NO_OFFSET(Entity p0, Vector3 p1, BOOL p2, BOOL p3, BOOL p4, float p5) { vh::invoke<void>(0x53E25C7ADC65CCAEull, p0, p1, p2, p3, p4, p5); }
static inline void SET_ENTITY_HEADING(Entity p0, float p1) { vh::invoke<void>(0xBA3B9AE430D463F9ull, p0, p1); }
static inline void SET_ENTITY_HEALTH(Entity p0, int p1, Entity p2, BOOL p3, BOOL p4) { vh::invoke<void>(0x742054EA53D89812ull, p0, p1, p2, p3, p4); }
static inline void SET_ENTITY_INVINCIBLE(Entity p0, BOOL p1) { vh::invoke<void>(0x3BD903475A3C78C9ull, p0, p1); }
static inline void SET_ENTITY_MAX_HEALTH(Entity p0, int p1) { vh::invoke<void>(0x7A68274AE9918309ull, p0, p1); }
static inline void SET_ENTITY_VELOCITY(Entity p0, Vector3 p1) { vh::invoke<void>(0x91692E90E3664484ull, p0, p1); }
static inline void SET_ENTITY_VISIBLE(Entity p0, BOOL p1) { vh::invoke<void>(0x37B27ED0E86B4B03ull, p0, p1); }
static inline int _GET_ENTITIES_NEAR_POINT(Vector3 p0, float p1, int p2, int p3) { return vh::invoke<int>(0xF9ACE1E1A64A83B4ull, p0, p1, p2, p3); }
}  // namespace ENTITY

namespace FIRE {
static inline void START_ENTITY_FIRE(Entity p0, float p1, int p2, int p3) { vh::invoke<void>(0x5BB297DD3B238BE7ull, p0, p1, p2, p3); }
static inline int START_SCRIPT_FIRE(Vector3 p0, float p1, Any p2, float p3, int p4) { return vh::invoke<int>(0xFBAFC777947C9E81ull, p0, p1, p2, p3, p4); }
static inline void STOP_FIRE_IN_RANGE(Vector3 p0, float p1) { vh::invoke<void>(0x42BDE8F724C70DB8ull, p0, p1); }
}  // namespace FIRE

namespace GRAPHICS {
static inline BOOL DOES_PARTICLE_FX_LOOPED_EXIST(int p0) { return vh::invoke<BOOL>(0x9E1770D5622A500Aull, p0); }
static inline void DRAW_LIGHT_WITH_RANGE(Vector3 p0, int p1, int p2, int p3, float p4, float p5) { vh::invoke<void>(0xF206D80B2D261FB3ull, p0, p1, p2, p3, p4, p5); }
static inline void SET_PARTICLE_FX_LOOPED_EVOLUTION(int p0, int p1, float p2, BOOL p3) { vh::invoke<void>(0x4F05327FC98B0C76ull, p0, p1, p2, p3); }
static inline void SET_PARTICLE_FX_LOOPED_OFFSETS(int p0, Vector3 p1, Vector3 p2) { vh::invoke<void>(0x36B017C42C5B56A0ull, p0, p1, p2); }
static inline void SET_PARTICLE_FX_LOOPED_SCALE(int p0, float p1) { vh::invoke<void>(0x672F6C48E561E3F2ull, p0, p1); }
static inline void STOP_PARTICLE_FX_LOOPED(int p0, BOOL p1) { vh::invoke<void>(0xF774ECC4DD68F0C5ull, p0, p1); }
static inline void USE_PARTICLE_FX_ASSET(int p0) { vh::invoke<void>(0x3DCB22ED5EF24F80ull, p0); }
}  // namespace GRAPHICS

namespace INTERIOR {
static inline int GET_INTERIOR_FROM_ENTITY(Entity p0) { return vh::invoke<int>(0xA89B909E4BE89767ull, p0); }
}  // namespace INTERIOR

namespace ITEMSET {
static inline int CREATE_ITEMSET(BOOL p0) { return vh::invoke<int>(0xCCDFF9A55E50E9F7ull, p0); }
static inline void DESTROY_ITEMSET(int p0) { vh::invoke<void>(0xEFAB646D8ED43960ull, p0); }
static inline int GET_INDEXED_ITEM_IN_ITEMSET(int p0, int p1) { return vh::invoke<int>(0xF05489EDD8A5D1D3ull, p0, p1); }
}  // namespace ITEMSET

namespace MISC {
static inline BOOL GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3 p0, Any p1, Any p2) { return vh::invoke<BOOL>(0x9CE61954D5D63565ull, p0, p1, p2); }
static inline Entity _GET_ENTITY_FROM_ITEM(int p0) { return vh::invoke<Entity>(0x2B1050F111FB3F50ull, p0); }
}  // namespace MISC

namespace PAD {
static inline void DISABLE_CONTROL_ACTION(int p0, Hash p1, BOOL p2) { vh::invoke<void>(0xF863094301664992ull, p0, p1, p2); }
static inline void SET_CONTROL_SHAKE(int p0, int p1, int p2) { vh::invoke<void>(0xECA72F2AB74C7793ull, p0, p1, p2); }
static inline BOOL SET_CONTROL_VALUE_NEXT_FRAME(int p0, Hash p1, float p2) { return vh::invoke<BOOL>(0x045C4FA1175DA798ull, p0, p1, p2); }
}  // namespace PAD

namespace PED {
static inline void APPLY_DAMAGE_TO_PED(Entity p0, int p1, int p2, Entity p3, BOOL p4, Hash p5) { vh::invoke<void>(0x29C0E72B968EA831ull, p0, p1, p2, p3, p4, p5); }
static inline void GET_PED_NEARBY_PEDS(Entity p0, Any p1, int p2) { vh::invoke<void>(0x8173B594DC070A03ull, p0, p1, p2); }
static inline void GET_PED_NEARBY_VEHICLES(Entity p0, Any p1) { vh::invoke<void>(0x05DEF27D30079634ull, p0, p1); }
static inline Entity GET_VEHICLE_PED_IS_USING(Entity p0, BOOL p1) { return vh::invoke<Entity>(0xE5D157829F6B52FEull, p0, p1); }
static inline BOOL IS_PED_A_PLAYER(Entity p0) { return vh::invoke<BOOL>(0x73934974EDACB3CBull, p0); }
static inline BOOL IS_PED_FLEEING(Entity p0) { return vh::invoke<BOOL>(0xC7E07B7D44331FF4ull, p0); }
static inline BOOL IS_PED_IN_ANY_VEHICLE(Entity p0, BOOL p1, BOOL p2, BOOL p3) { return vh::invoke<BOOL>(0xE2DA35F466854298ull, p0, p1, p2, p3); }
static inline BOOL IS_PED_RAGDOLL(Entity p0) { return vh::invoke<BOOL>(0xA7E3A4AAB81B1688ull, p0); }
static inline BOOL IS_PED_SWIMMING(Entity p0) { return vh::invoke<BOOL>(0xED6A4B3D621CD89Cull, p0); }
static inline void SET_PED_CAN_RAGDOLL(Entity p0, BOOL p1) { vh::invoke<void>(0xA95AB1D54ED7C88Full, p0, p1); }
}  // namespace PED

namespace PLAYER {
static inline void CLEAR_PLAYER_WANTED_LEVEL(Entity p0) { vh::invoke<void>(0x6D738559B1B46693ull, p0); }
static inline int GET_MAX_WANTED_LEVEL() { return vh::invoke<int>(0x1D4867B52FB3052Eull); }
static inline int GET_PLAYER_WANTED_LEVEL(Entity p0) { return vh::invoke<int>(0xF6740262543ACD06ull, p0); }
static inline Entity PLAYER_PED_ID() { return vh::invoke<Entity>(0x6471F11FF69D8A77ull); }
static inline void RAISE_PLAYER_WANTED_LEVEL(Entity p0, int p1) { vh::invoke<void>(0x88C97E5E37D82C5Full, p0, p1); }
}  // namespace PLAYER

namespace SHAPETEST {
static inline int START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(Vector3 p0, Vector3 p1, int p2, Entity p3, int p4) { return vh::invoke<int>(0x5CE1AA79C886F927ull, p0, p1, p2, p3, p4); }
}  // namespace SHAPETEST

namespace STREAMING {
static inline BOOL HAS_NAMED_PTFX_ASSET_LOADED(Hash p0) { return vh::invoke<BOOL>(0x6EC70A299A448D0Dull, p0); }
static inline BOOL IS_PLAYER_SWITCH_IN_PROGRESS() { return vh::invoke<BOOL>(0xAD6886E212DF34E0ull); }
static inline void REQUEST_COLLISION_AT_COORD(Vector3 p0) { vh::invoke<void>(0x9D5FCC36F5C8DF0Eull, p0); }
static inline void REMOVE_NAMED_PTFX_ASSET(Hash p0) { vh::invoke<void>(0x61E37E5D0DF7997Dull, p0); }
static inline void REQUEST_NAMED_PTFX_ASSET(Hash p0) { vh::invoke<void>(0x43F2B1700D4DCAC4ull, p0); }
}  // namespace STREAMING

namespace TASK {
static inline void TASK_FLEE_PED(Entity p0, Entity p1, int p2, int p3) { vh::invoke<void>(0x9202831602BAE8A5ull, p0, p1, p2, p3); }
static inline void TASK_KNOCKED_OUT(Entity p0, int p1, BOOL p2) { vh::invoke<void>(0xF5B6A5D706FBD80Full, p0, p1, p2); }
}  // namespace TASK

namespace VEHICLE {
static inline void EXPLODE_VEHICLE(Entity p0, BOOL p1, BOOL p2, Entity p3) { vh::invoke<void>(0x13A896288A231261ull, p0, p1, p2, p3); }
static inline Entity GET_PED_IN_VEHICLE_SEAT(Entity p0, int p1) { return vh::invoke<Entity>(0x8F49AC9944BF22DDull, p0, p1); }
static inline void SET_VEHICLE_ALARM(Entity p0, BOOL p1) { vh::invoke<void>(0xAF1B44ADE11A2AB3ull, p0, p1); }
}  // namespace VEHICLE

namespace WATER {
static inline BOOL GET_WATER_HEIGHT_NO_WAVES(Vector3 p0, Any p1) { return vh::invoke<BOOL>(0x5D9D3FC0230C96F5ull, p0, p1); }
}  // namespace WATER

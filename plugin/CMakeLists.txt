cmake_minimum_required(VERSION 3.28)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# C++ 모듈을 쓰지 않는다. 스캔을 켜 두면 도중에 끊긴 빌드 뒤로 ninja가 dyndep를 읽다 매번 멈춘다(ninja-build/ninja#2575).
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(POE_BUILD_ROOT "" CACHE PATH "빌드 산출물을 둘 폴더(프리셋에서 지정)")
set(POE_PACKAGE_DIR "${POE_BUILD_ROOT}/package" CACHE PATH "모드 폴더 모양으로 묶은 산출물")
set(POE_COMMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../external/CommonLibSSE-NG" CACHE PATH "저장소의 CommonLibSSE-NG v16.4.0 서브모듈")
set(POE_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../data" CACHE PATH "데이터 팩·언어 팩 폴더")
set(POE_CONTENT_GENERATION "1" CACHE STRING "콘텐츠 세대 (0: PoE1, 1: PoE2)")
set_property(CACHE POE_CONTENT_GENERATION PROPERTY STRINGS "0" "1")
unset(POE_ESP_FILE CACHE)
set(POE_MAPS_PACK_DIR "G:/skyrim-build/SkyrimPoE-maps" CACHE PATH "지도 팩 ESP와 목록 파일 폴더")
set(POE_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ui" CACHE PATH "UI 화면 폴더(Magelight UI)")
set(POE_OAR_PACKAGER "${CMAKE_CURRENT_SOURCE_DIR}/../tools/package_oar.py" CACHE FILEPATH "사이클론 OAR 패키징 스크립트")
set(POE_VFX_GENERATOR "${CMAKE_CURRENT_SOURCE_DIR}/../tools/vfx/build_vfx_nifs.py" CACHE FILEPATH "절차적 VFX NIF 생성기")
set(POE_VFX_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../data/vfx" CACHE PATH "절차적 VFX NIF 폴더")

if(POE_CONTENT_GENERATION STREQUAL "0")
    set(POE_ESP_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../esp/gen0/SkyrimPoE.esp")
elseif(POE_CONTENT_GENERATION STREQUAL "1")
    set(POE_ESP_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../esp/SkyrimPoE.esp")
else()
    message(FATAL_ERROR "POE_CONTENT_GENERATION은 0 또는 1이어야 합니다. 지정한 값: '${POE_CONTENT_GENERATION}'")
endif()
set(POE_PACK_SOURCE_DIR "${POE_DATA_DIR}/packs/gen${POE_CONTENT_GENERATION}")
set(POE_RULES_PACK "${POE_DATA_DIR}/packs/rules.json")
set(missing_content_files "")
foreach(path IN ITEMS
    "${POE_PACK_SOURCE_DIR}/core.json"
    "${POE_PACK_SOURCE_DIR}/tree.json"
    "${POE_PACK_SOURCE_DIR}/items.json"
    "${POE_RULES_PACK}"
    "${POE_ESP_FILE}"
)
    if(NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
        string(APPEND missing_content_files "\n  ${path}")
    endif()
endforeach()
if(NOT missing_content_files STREQUAL "")
    message(FATAL_ERROR "콘텐츠 세대 ${POE_CONTENT_GENERATION} 빌드에 필요한 파일이 없습니다:${missing_content_files}")
endif()

if(NOT POE_BUILD_ROOT)
    message(FATAL_ERROR "POE_BUILD_ROOT가 비어 있습니다. CMakePresets.json의 프리셋으로 구성하세요.")
endif()
if(NOT EXISTS "${POE_COMMONLIB_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "CommonLibSSE-NG를 찾지 못했습니다: '${POE_COMMONLIB_DIR}'. "
        "저장소의 서브모듈 또는 POE_COMMONLIB_DIR 설정을 확인하세요.")
endif()

project(SkyrimPoE VERSION 0.1.0 LANGUAGES CXX)

find_package(nlohmann_json CONFIG REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_custom_target(check_gem_tables
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/../tools/esp/gen_gem_tables.py" --check
    VERBATIM
)
add_custom_target(check_uncut_tables
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/../tools/esp/gen_uncut_tables.py" --check
    VERBATIM
)
add_custom_target(check_currency_tables
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/../tools/esp/gen_currency_tables.py" --check
    VERBATIM
)
add_custom_target(check_item_form_tables
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/../tools/esp/gen_item_form_tables.py" --check
    VERBATIM
)

# 1. 엔진 비의존 순수 코어 정적 라이브러리 (DLL과 ctest가 공용)
add_library(skyrimpoe_core STATIC
    src/core/Config.cpp
    src/core/DataPack.cpp
    src/core/ContentCheck.cpp
    src/core/ContentFeatures.cpp
    src/core/RulesPack.cpp
    src/core/EspFormCheck.cpp
    src/core/SaveGeneration.cpp
    src/core/Migration.cpp
    src/core/SaveRecordFormat.cpp
    src/core/SaveRecords.cpp
    src/core/CommandQueue.cpp
    src/core/StatEngine.cpp
    src/core/DamageConversion.cpp
    src/core/EnergyShield.cpp
    src/core/CycloneState.cpp
    src/core/SkillSystem.cpp
    src/core/Gen1SpellDelivery.cpp
    src/core/MetaBuffCore.cpp
    src/core/NativeBinding.cpp
    src/core/InputAssignment.cpp
    src/core/BowShotState.cpp
    src/core/BowSupports.cpp
    src/core/StarterChoice.cpp
    src/core/BowGemStats.cpp
    src/core/WeaponClass.cpp
    src/core/GemHelp.cpp
    src/core/HeraldCore.cpp
    src/core/KillTracker.cpp
    src/core/GemTransaction.cpp
    src/core/UncutGems.cpp
    src/core/PassiveTreeData.cpp
    src/core/GrantedSkills.cpp
    src/core/SandDisk.cpp
    src/core/BladePillar.cpp
    src/core/BloodLoss.cpp
    src/core/RunicWard.cpp
    src/core/ChayulaFlames.cpp
    src/core/ReachGeometry.cpp
    src/core/FragmentShot.cpp
    src/core/PowerSkills.cpp
    src/core/ColdBow.cpp
    src/core/EvasiveBuffs.cpp
    src/core/ElementalFields.cpp
    src/core/PopularSupports.cpp
    src/core/SwordSkills.cpp
    src/core/SwordActions.cpp
    src/core/SpiritSkills.cpp
    src/core/RallySkills.cpp
    src/core/RetinueSkills.cpp
    src/core/BowExpansion.cpp
    src/core/CrushSkills.cpp
    src/core/DaggerSkills.cpp
    src/core/FieldSpells.cpp
    src/core/Warcries.cpp
    src/core/PassiveTree.cpp
    src/core/PassiveStatParser.cpp
    src/core/Totems.cpp
    src/core/TotemSave.cpp
    src/core/StormPassives.cpp
    src/core/WeaponPassives.cpp
    src/core/EquipmentPassives.cpp
    src/core/AllyPassives.cpp
    src/core/GuardPassives.cpp
    src/core/ItemData.cpp
    src/core/ItemDisplayName.cpp
    src/core/Gen1ItemPack.cpp
    src/core/Gen1ItemRoll.cpp
    src/core/Gen1Currency.cpp
    src/core/Gen1ItemRecord.cpp
    src/core/GridInventory.cpp
    src/core/SkyUiTooltip.cpp
    src/core/ItemTooltipLines.cpp
    src/core/Gen1ItemStats.cpp
    src/core/PictureCutout.cpp
    src/core/Gen1LootTable.cpp
    src/core/Gen1MapDrops.cpp
    src/core/Gen1DropForms.cpp
    src/core/ItemAffixParser.cpp
    src/core/ItemCrafting.cpp
    src/core/ItemFormatter.cpp
    src/core/LootTable.cpp
    src/core/CharmSystem.cpp
    src/core/Gen1Charms.cpp
    src/core/AilmentSystem.cpp
    src/core/MonsterModSystem.cpp
    src/core/WorldStampLink.cpp
    src/core/MapSystem.cpp
    src/core/MapPack.cpp
    src/core/MapTravel.cpp
    src/core/EnemyEsHud.cpp
    src/core/HitReaction.cpp
    src/core/HitImpact.cpp
    src/core/UserSettings.cpp
)
option(POE_TOOLTIP_TEST_HOOKS "AutoTest 툴팁 뷰 실패 주입" OFF)
if(POE_TOOLTIP_TEST_HOOKS)
    target_compile_definitions(skyrimpoe_core PUBLIC POE_TOOLTIP_TEST_HOOKS=1)
endif()
target_include_directories(skyrimpoe_core PUBLIC src)
target_compile_definitions(skyrimpoe_core PUBLIC NOMINMAX)
target_compile_options(skyrimpoe_core PRIVATE /utf-8 /W4)
target_link_libraries(skyrimpoe_core PUBLIC nlohmann_json::nlohmann_json PRIVATE bcrypt)
add_dependencies(skyrimpoe_core check_gem_tables check_uncut_tables check_currency_tables check_item_form_tables)

# 2. SKSE 플러그인 DLL (CommonLibSSE-NG v16.4.0, SE+AE 겸용 틀 + AE 1.6.1170 우선)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(REX_OPTION_INI OFF CACHE BOOL "" FORCE)
set(REX_OPTION_JSON OFF CACHE BOOL "" FORCE)
set(REX_OPTION_TOML OFF CACHE BOOL "" FORCE)
set(SKSE_SUPPORT_XBYAK OFF CACHE BOOL "" FORCE)
add_subdirectory("${POE_COMMONLIB_DIR}" "${CMAKE_BINARY_DIR}/CommonLibSSE-NG" EXCLUDE_FROM_ALL)
include("${POE_COMMONLIB_DIR}/cmake/CommonLibSSE.cmake")

add_commonlibsse_plugin(${PROJECT_NAME}
    NAME "SkyrimPoE"
    VERSION "${PROJECT_VERSION}"
    COMPATIBLE_RUNTIMES "1.6.1170" "1.5.97"
    SOURCES
        src/main.cpp
        src/runtime/MainUpdateHook.cpp
        src/runtime/UniqueIdUtil.cpp
        src/runtime/ItemDescribe.cpp
        src/runtime/SkyUiTooltip.cpp
        src/runtime/SkyUiTooltipView.cpp
        src/runtime/GridProvider.cpp
        src/runtime/GemInventory.cpp
        src/runtime/UncutGemRuntime.cpp
        src/runtime/ItemTracker.cpp
        src/runtime/ItemDisplayNameRuntime.cpp
        src/runtime/EquipmentSync.cpp
        src/runtime/CraftingRuntime.cpp
        src/runtime/WorldDropTracker.cpp
        src/runtime/SaveLoad.cpp
        src/runtime/TotemRuntime.cpp
        src/runtime/TotemWorld.cpp
        src/runtime/CompanionActors.cpp
        src/runtime/CastShow.cpp
        src/runtime/HandThrow.cpp
        src/runtime/MigrationRuntime.cpp
        src/runtime/ModState.cpp
        src/runtime/SkillExecution.cpp
        src/runtime/HitReaction.cpp
        src/runtime/BodyBend.cpp
        src/runtime/HitImpact.cpp
        src/runtime/MapDeviceRuntime.cpp
        src/runtime/MapPackRuntime.cpp
        src/runtime/MonsterRuntime.cpp
        src/runtime/AilmentRuntime.cpp
        src/runtime/ProjectileRuntime.cpp
        src/runtime/ProxySpellRuntime.cpp
        src/runtime/MetaRuntime.cpp
        src/runtime/BuffRuntime.cpp
        src/runtime/NativeSpellRuntime.cpp
        src/runtime/PassiveRuntime.cpp
        src/runtime/SandDiskRuntime.cpp
        src/runtime/BladePillarRuntime.cpp
        src/runtime/SkillBuffRuntime.cpp
        src/runtime/ColdBowRuntime.cpp
        src/runtime/EvasiveBuffRuntime.cpp
        src/runtime/ElementalFieldRuntime.cpp
        src/runtime/WarcryRuntime.cpp
        src/runtime/SwordSkillRuntime.cpp
        src/runtime/SwordActionRuntime.cpp
        src/runtime/SpiritRuntime.cpp
        src/runtime/RetinueRuntime.cpp
        src/runtime/RallyRuntime.cpp
        src/runtime/DaggerSkillRuntime.cpp
        src/runtime/CrushRuntime.cpp
        src/runtime/BowExpansionRuntime.cpp
        src/runtime/BowMirageRuntime.cpp
        src/runtime/FieldSpellRuntime.cpp
        src/runtime/MeleeReachRuntime.cpp
        src/runtime/SummonLimitRuntime.cpp
        src/runtime/GrantedAttack.cpp
        src/runtime/BloodLossRuntime.cpp
        src/runtime/RunicWardRuntime.cpp
        src/runtime/InfusionRuntime.cpp
        src/runtime/BlastLight.cpp
        src/runtime/ModelEffects.cpp
        src/runtime/BodyLook.cpp
        src/runtime/CameraShake.cpp
        src/runtime/CameraHold.cpp
        src/runtime/SlowMoment.cpp
        src/runtime/HeadTracking.cpp
        src/runtime/SoundEffects.cpp
        src/runtime/SkillCues.cpp
        src/runtime/BreachRuntime.cpp
        src/runtime/CombatHooks.cpp
        src/runtime/CycloneClip.cpp
        src/runtime/SkillMotion.cpp
        src/runtime/CycloneRuntime.cpp
        src/runtime/SkillCombo.cpp
        src/runtime/MeleeProbe.cpp
        src/runtime/BowShotRuntime.cpp
        src/runtime/BowCombatRuntime.cpp
        src/runtime/BowProjectileRuntime.cpp
        src/runtime/BowGemRuntime.cpp
        src/runtime/FragmentRuntime.cpp
        src/runtime/NativeAttackRuntime.cpp
        src/runtime/DeathListener.cpp
        src/runtime/UiBridge.cpp
        src/runtime/UiHost.cpp
        src/runtime/GearPictures.cpp
        src/runtime/UserSettingsStore.cpp
        src/runtime/SettingsMenu.cpp
        src/runtime/TooltipProbe.cpp
        src/runtime/TooltipProbeMenu.cpp
        src/runtime/TrueHudBridge.cpp
        src/runtime/AutoTest.cpp
)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
# 활 장면까지 포함하는 AutoTest 번역 단위는 MSVC 기본 COFF 섹션 수를 넘는다.
set_property(SOURCE src/runtime/AutoTest.cpp APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/bigobj>")
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX)
target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /W4)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_link_libraries(${PROJECT_NAME} PRIVATE skyrimpoe_core)
target_link_options(${PROJECT_NAME} PRIVATE /MAP)

# 3. 엔진 비의존 단위 테스트 (ctest)
enable_testing()
add_executable(skyrimpoe_tests
    tests/test_main.cpp
    tests/test_totems.cpp
    tests/test_totem_save.cpp
    tests/test_storm_passives.cpp
    tests/test_weapon_passives.cpp
    tests/test_equipment_passives.cpp
    tests/test_ally_passives.cpp
    tests/test_guard_passives.cpp
    tests/test_node_bundle.cpp
    tests/test_datapack.cpp
    tests/test_content_check.cpp
    tests/test_rules_pack.cpp
    tests/test_esp_form_check.cpp
    tests/test_save_generation.cpp
    tests/test_migration.cpp
    tests/test_migration_runtime.cpp
    tests/test_legacy_run_refund.cpp
    tests/test_save_records.cpp
    tests/test_item_display_name.cpp
    tests/test_conversion.cpp
    tests/test_command_queue.cpp
    tests/test_tooltip_probe.cpp
    tests/test_cyclone_coc.cpp
    tests/test_kill_tracker.cpp
    tests/test_gem_transaction.cpp
    tests/test_gem_generation.cpp
    tests/test_p4b_gem_core.cpp
    tests/test_p4b2_spell_calc.cpp
    tests/test_p4b2_spell_delivery.cpp
    tests/test_p4b3_meta_buff_core.cpp
    tests/test_p4b4_melee_core.cpp
    tests/test_p4b5_binding.cpp
    tests/test_p4b5_answers.cpp
    tests/test_p4b5_bow_state.cpp
    tests/test_p4b5_bow_effects.cpp
    tests/test_p4b5_bow_help.cpp
    tests/test_gems2.cpp
    tests/test_p4b3_ready.cpp
    tests/test_native_binding.cpp
    tests/test_native_damage.cpp
    tests/test_weapon_hit_scale.cpp
    tests/test_vanilla_hit_dot.cpp
    tests/test_charges.cpp
    tests/test_passive_tree.cpp
    tests/test_passive_tree_poe2.cpp
    tests/test_passive_choices.cpp
    tests/test_runic_ward.cpp
    tests/test_chayula_flames.cpp
    tests/test_sand_disk.cpp
    tests/test_blade_pillar.cpp
    tests/test_blood_loss.cpp
    tests/test_passive_bundle2.cpp
    tests/test_passive_bundle3.cpp
    tests/test_passive_conditions.cpp
    tests/test_passive_stats.cpp
    tests/test_passive_parse_report.cpp
    tests/test_projectile_stats.cpp
    tests/test_sound_cues.cpp
    tests/test_skill_buffs.cpp
    tests/test_cold_bow.cpp
    tests/test_evasive_buffs.cpp
    tests/test_elemental_fields.cpp
    tests/test_popular_supports.cpp
    tests/test_sword_skills.cpp
    tests/test_field_spells.cpp
    tests/test_spirit_skills.cpp
    tests/test_popular_showcase.cpp
    tests/test_retinue_skills.cpp
    tests/test_gem_help30.cpp
    tests/test_extra_banners.cpp
    tests/test_mana_overflow.cpp
    tests/test_sword_actions.cpp
    tests/test_crush_skills.cpp
    tests/test_dagger_skills.cpp
    tests/test_bow_expansion.cpp
    tests/test_rally_skills.cpp
    tests/test_warcries.cpp
    tests/test_fragment_shot.cpp
    tests/test_spirit_breakdown.cpp
    tests/test_socket_preview.cpp
    tests/test_items.cpp
    tests/test_p5_item_pack.cpp
    tests/test_p5_item_roll.cpp
    tests/test_p5_currency.cpp
    tests/test_p5_crafting.cpp
    tests/test_untracked_crafting_target.cpp
    tests/test_p5_item_record.cpp
    tests/test_p5_affix_vocab.cpp
    tests/test_sky_ui_tooltip.cpp
    tests/test_grid.cpp
    tests/test_p5_item_stats.cpp
    tests/test_picture_cutout.cpp
    tests/test_p5_loot_table.cpp
    tests/test_p5_drop_forms.cpp
    tests/test_p5_identification.cpp
    tests/test_p5_charms.cpp
    tests/test_stage5.cpp
    tests/test_world_stamp_link.cpp
    tests/test_hit_reaction.cpp
    tests/test_hit_impact.cpp
    tests/test_camera_shake.cpp
    tests/test_camera_hold.cpp
    tests/test_buff_cyclone_show.cpp
    tests/test_cyclone_spin.cpp
    tests/test_skill_motion.cpp
    tests/test_head_tracking_hold.cpp
    tests/test_content_features.cpp
    tests/test_stage6.cpp
    tests/test_map_difficulty.cpp
    tests/test_gen1_map_rules.cpp
    tests/test_map_pack.cpp
    tests/test_map_auto_exits.cpp
    tests/test_map_save.cpp
    tests/test_map_runtime_rules.cpp
    tests/test_map_kill_rewards.cpp
    tests/test_map_travel.cpp
    tests/test_map_spawn_disable_wait.cpp
    tests/test_enemy_es_hud.cpp
    tests/test_user_settings.cpp
    tests/test_cast_clock.cpp
    tests/test_combo_key.cpp
    tests/test_throw_arm.cpp
)
target_compile_options(skyrimpoe_tests PRIVATE /utf-8 /W4)
target_compile_definitions(skyrimpoe_tests PRIVATE
    POE_TEST_DATA_DIR="${POE_DATA_DIR}"
    POE_TEST_PLUGIN_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(skyrimpoe_tests PRIVATE skyrimpoe_core)
add_test(NAME skyrimpoe_core_tests COMMAND skyrimpoe_tests)
foreach(suite IN ITEMS compiler package esp poe2 save)
    set(suite_dir "${CMAKE_CURRENT_SOURCE_DIR}/../tools/${suite}")
    add_test(NAME skyrimpoe_python_${suite}
        COMMAND "${Python3_EXECUTABLE}" -I -m pytest -q "${suite_dir}"
        WORKING_DIRECTORY "${suite_dir}"
    )
endforeach()
set_tests_properties(skyrimpoe_python_compiler PROPERTIES
    ENVIRONMENT "POE_PLUGIN_TEST_EXE=$<TARGET_FILE:skyrimpoe_tests>"
)

# 4. 모드 폴더 모양 패키징 (DLL + INI + ESP + 데이터/언어 팩 + Magelight UI 화면 + 사이클론 OAR)
# 결정 169, R4: package_mod 실행 시점에 ESP·목록이 한 쌍인지 확인한다.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/VerifyMapsPack.cmake" CONTENT [=[
# esp·manifest: 검사할 ESP와 목록 파일 경로(원본 팩 폴더와 패키지 양쪽에 쓴다)
foreach(path IN ITEMS "${esp}" "${manifest}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "지도 팩 파일을 찾을 수 없습니다: ${path}")
    endif()
endforeach()
file(READ "${manifest}" json)
string(JSON format_type ERROR_VARIABLE format_error TYPE "${json}" manifestFormat)
if(NOT format_error)
    string(JSON format ERROR_VARIABLE format_error GET "${json}" manifestFormat)
endif()
if(format_error OR NOT format_type STREQUAL "NUMBER" OR NOT format STREQUAL "4")
    message(FATAL_ERROR "지도 목록 형식 4가 필요합니다: ${manifest}")
endif()
# 형식 4: 최상위 숫자 exitZoneRadius(결정 177 ③ 재보완)가 있어야 런타임이 팩을 받는다.
string(JSON radius_type ERROR_VARIABLE radius_error TYPE "${json}" exitZoneRadius)
if(radius_error OR NOT radius_type STREQUAL "NUMBER")
    message(FATAL_ERROR "지도 목록에 숫자 exitZoneRadius가 없습니다: ${manifest}")
endif()
# 런타임(core/MapPack.h kMaxExitZoneRadius)과 같은 범위여야 설치 뒤 팩 전체가 거부되지 않는다.
string(JSON radius GET "${json}" exitZoneRadius)
if(NOT radius GREATER 0 OR radius GREATER 10000)
    message(FATAL_ERROR "지도 목록의 exitZoneRadius(${radius})는 0보다 크고 10000 이하여야 합니다: ${manifest}")
endif()
# 형식 3부터: 던전마다 숫자 navmeshMinZ가 있어야 런타임이 팩을 받는다(결정 177 ③).
string(JSON dungeon_count ERROR_VARIABLE dungeons_error LENGTH "${json}" dungeons)
if(dungeons_error OR dungeon_count EQUAL 0)
    message(FATAL_ERROR "지도 목록의 dungeons를 읽지 못했습니다: ${manifest}")
endif()
math(EXPR last_dungeon "${dungeon_count} - 1")
foreach(index RANGE ${last_dungeon})
    string(JSON z_type ERROR_VARIABLE z_error TYPE "${json}" dungeons ${index} navmeshMinZ)
    if(z_error OR NOT z_type STREQUAL "NUMBER")
        message(FATAL_ERROR "지도 목록의 던전 ${index}에 숫자 navmeshMinZ가 없습니다: ${manifest}")
    endif()
endforeach()
string(JSON expected ERROR_VARIABLE hash_error GET "${json}" espSha256)
if(hash_error)
    message(FATAL_ERROR "지도 목록의 espSha256을 읽지 못했습니다: ${manifest}")
endif()
string(TOLOWER "${expected}" expected)
file(SHA256 "${esp}" actual)
if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "지도 팩 ESP와 목록 SHA-256 불일치. 목록: ${expected}, ESP: ${actual}")
endif()
]=])
set(POE_PACKAGE_STAMP "${CMAKE_CURRENT_SOURCE_DIR}/../tools/package/stamp.py")
include(FetchContent)
FetchContent_GetProperties(hde64 SOURCE_DIR hde64_license_source_dir)
if(POE_CONTENT_GENERATION STREQUAL "1")
    set(acheron_validation_path "SKSE/Acheron/Validation")
    set(acheron_package_commands
        COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/${acheron_validation_path}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/dist/${acheron_validation_path}/SkyrimPoE.yaml"
            "${POE_PACKAGE_DIR}/${acheron_validation_path}/SkyrimPoE.yaml"
    )
endif()
# 화염구의 폭발 낱장(tools/vfx/blast/draw.py). 연소 둘, 저마다 불 여덟 장과 연기 네 장
set(POE_BLAST_SHEETS)
foreach(simulation 1 2)
    foreach(sheet fire0 fire1 fire2 fire3 fire4 fire5 fire6 fire7 bit0 smoke0 smoke1 smoke2 smoke3)
        list(APPEND POE_BLAST_SHEETS "${POE_VFX_DIR}/fireball_blast${simulation}_${sheet}.dds")
    endforeach()
endforeach()
add_custom_target(package_mod
    # 이전 빌드의 팩이 섞이지 않도록 packs를 포함한 패키지 전체를 새로 만든다.
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${POE_PACKAGE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}"
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        licenses --package "${POE_PACKAGE_DIR}"
        --commonlib-dir "${POE_COMMONLIB_DIR}"
        --hde64-dir "${hde64_license_source_dir}"
        --vcpkg-share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share"
    COMMAND ${CMAKE_COMMAND}
        "-Desp=${POE_MAPS_PACK_DIR}/SkyrimPoE_Maps.esp"
        "-Dmanifest=${POE_MAPS_PACK_DIR}/SkyrimPoE_Maps.json"
        -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyMapsPack.cmake"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/packs"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/maps"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/lang"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:SkyrimPoE>"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/dist/SKSE/Plugins/SkyrimPoE.ini"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE.ini"
    ${acheron_package_commands}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_ESP_FILE}"
        "${POE_PACKAGE_DIR}/SkyrimPoE.esp"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_MAPS_PACK_DIR}/SkyrimPoE_Maps.esp"
        "${POE_PACKAGE_DIR}/SkyrimPoE_Maps.esp"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_MAPS_PACK_DIR}/SkyrimPoE_Maps.json"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/maps/SkyrimPoE_Maps.json"
    # 복사한 두 파일이 여전히 한 쌍인지 패키지에서 다시 확인한다(검사와 복사 사이에 팩이 바뀐 경우).
    COMMAND ${CMAKE_COMMAND}
        "-Desp=${POE_PACKAGE_DIR}/SkyrimPoE_Maps.esp"
        "-Dmanifest=${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/maps/SkyrimPoE_Maps.json"
        -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyMapsPack.cmake"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_DATA_DIR}/lang/ko-KR.json"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/lang/ko-KR.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_DATA_DIR}/lang/en-US.json"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/lang/en-US.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/index.html"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/index.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/style.css"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/style.css"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/app.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/app.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/tree.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/tree.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/gear.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/gear.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/maps.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/maps.js"
    # 결정 311: HUD 뷰 페이지(HUD 레이어, 패널과 같은 폴더의 style.css·img를 씀)
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/hud.html"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/hud.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/hud.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/hud.js"
    # 젬 문양(결정 557), HUD와 화면 배치가 함께 쓰는 조각 그림과 화면 배치(결정 556)
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/gem-art.js"
        "${POE_UI_DIR}/hud-pieces.js"
        "${POE_UI_DIR}/layout.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/tooltip.html"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/tooltip.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/tooltip.js"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/tooltip.js"
    # 창틀 장식 그림(결정 310, tools/ui-art/make_frame_art.py로 만듦)
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/img"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_UI_DIR}/img/grain.png"
        "${POE_UI_DIR}/img/corner.png"
        "${POE_UI_DIR}/img/rule.png"
        "${POE_UI_DIR}/img/lock.png"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/img"
    # 장비 탭 그림(결정 571, tools/ui-art/make_gear_art.py와 make_orb_art.py로 만듦)
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${POE_UI_DIR}/img/gear"
        "${POE_PACKAGE_DIR}/Magelight/SkyrimPoE/views/panel/img/gear"
    COMMAND "${Python3_EXECUTABLE}" "${POE_OAR_PACKAGER}" --package-dir "${POE_PACKAGE_DIR}"
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_VFX_GENERATOR}" --out-dir "${POE_VFX_DIR}" --check
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/textures/SkyrimPoE/vfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${POE_BLAST_SHEETS}
        "${POE_PACKAGE_DIR}/textures/SkyrimPoE/vfx"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${POE_PACKAGE_DIR}/meshes/SkyrimPoE/vfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_VFX_DIR}/ball_lightning.nif"
        "${POE_VFX_DIR}/spark_proj.nif"
        "${POE_VFX_DIR}/ice_nova.nif"
        "${POE_VFX_DIR}/fireball_proj.nif"
        "${POE_VFX_DIR}/fireball_burst.nif"
        "${POE_VFX_DIR}/fireball_burst_b.nif"
        "${POE_VFX_DIR}/fireball_burst_c.nif"
        "${POE_VFX_DIR}/fireball_burst_d.nif"
        "${POE_VFX_DIR}/fireball_smoke.nif"
        "${POE_VFX_DIR}/fireball_smoke_b.nif"
        "${POE_VFX_DIR}/fireball_smoke_c.nif"
        "${POE_VFX_DIR}/fireball_smoke_d.nif"
        "${POE_VFX_DIR}/fireball_embers.nif"
        "${POE_VFX_DIR}/fireball_hand.nif"
        "${POE_VFX_DIR}/fireball_feet.nif"
        "${POE_VFX_DIR}/fireball_charge.nif"
        "${POE_VFX_DIR}/fireball_fizzle.nif"
        "${POE_VFX_DIR}/firebolt_hit.nif"
        "${POE_VFX_DIR}/fire_burst.nif"
        "${POE_VFX_DIR}/shock_burst.nif"
        "${POE_VFX_DIR}/slam_burst.nif"
        "${POE_VFX_DIR}/arc_bolt.nif"
        "${POE_VFX_DIR}/arc_bolt_b.nif"
        "${POE_VFX_DIR}/arc_bolt_c.nif"
        "${POE_VFX_DIR}/arc_hit.nif"
        "${POE_VFX_DIR}/hit_cut.nif"
        "${POE_VFX_DIR}/hit_crush.nif"
        "${POE_VFX_DIR}/hit_hard.nif"
        "${POE_VFX_DIR}/hit_fire.nif"
        "${POE_VFX_DIR}/hit_cold.nif"
        "${POE_VFX_DIR}/hit_lightning.nif"
        "${POE_VFX_DIR}/hit_chaos.nif"
        "${POE_VFX_DIR}/frost_bolt.nif"
        "${POE_VFX_DIR}/frost_burst.nif"
        "${POE_VFX_DIR}/frost_crust.nif"
        "${POE_VFX_DIR}/dart_puff.nif"
        "${POE_VFX_DIR}/frost_dart.nif"
        "${POE_VFX_DIR}/remnant_fire.nif"
        "${POE_VFX_DIR}/remnant_cold.nif"
        "${POE_VFX_DIR}/remnant_lightning.nif"
        "${POE_VFX_DIR}/ground_ignited.nif"
        "${POE_VFX_DIR}/ground_chilled.nif"
        "${POE_VFX_DIR}/snap_fire.nif"
        "${POE_VFX_DIR}/snap_cold.nif"
        "${POE_VFX_DIR}/snap_lightning.nif"
        "${POE_VFX_DIR}/infused_spark.nif"
        "${POE_VFX_DIR}/infused_ball.nif"
        "${POE_VFX_DIR}/lodged_dart.nif"
        "${POE_VFX_DIR}/sky_bolt.nif"
        "${POE_VFX_DIR}/bolt_impact.nif"
        "${POE_VFX_DIR}/poison_burst.nif"
        "${POE_VFX_DIR}/poison_ring.nif"
        "${POE_VFX_DIR}/storm_spark.nif"
        "${POE_VFX_DIR}/storm_charge.nif"
        "${POE_VFX_DIR}/ice_after.nif"
        "${POE_VFX_DIR}/fire_smoke.nif"
        "${POE_VFX_DIR}/fire_embers.nif"
        "${POE_VFX_DIR}/frost_after.nif"
        "${POE_VFX_DIR}/slam_after.nif"
        "${POE_VFX_DIR}/storm_scar.nif"
        "${POE_VFX_DIR}/herald_ice.nif"
        "${POE_VFX_DIR}/herald_ash.nif"
        "${POE_VFX_DIR}/plague_stream.nif"
        "${POE_VFX_DIR}/plague_splash.nif"
        "${POE_VFX_DIR}/aura_silver.nif"
        "${POE_VFX_DIR}/aura_blue.nif"
        "${POE_VFX_DIR}/aura_cold.nif"
        "${POE_VFX_DIR}/aura_fire.nif"
        "${POE_VFX_DIR}/aura_lightning.nif"
        "${POE_VFX_DIR}/aura_green.nif"
        "${POE_VFX_DIR}/aura_plague.nif"
        "${POE_VFX_DIR}/aura_gold.nif"
        "${POE_VFX_DIR}/aura_elemental.nif"
        "${POE_VFX_DIR}/meta_flash.nif"
        "${POE_VFX_DIR}/iron_shards.nif"
        "${POE_VFX_DIR}/iron_nova.nif"
        "${POE_VFX_DIR}/arctic_shards.nif"
        "${POE_VFX_DIR}/arctic_burst.nif"
        "${POE_VFX_DIR}/renewal.nif"
        "${POE_VFX_DIR}/cyclone_wind.nif"
        "${POE_VFX_DIR}/cyclone_steel.nif"
        "${POE_VFX_DIR}/cyclone_steel_low.nif"
        "${POE_VFX_DIR}/cyclone_fire.nif"
        "${POE_VFX_DIR}/cyclone_fire_low.nif"
        "${POE_VFX_DIR}/cyclone_cold.nif"
        "${POE_VFX_DIR}/cyclone_cold_low.nif"
        "${POE_VFX_DIR}/cyclone_lightning.nif"
        "${POE_VFX_DIR}/cyclone_lightning_low.nif"
        "${POE_VFX_DIR}/cyclone_wind_end.nif"
        "${POE_VFX_DIR}/cyclone_steel_end.nif"
        "${POE_VFX_DIR}/cyclone_steel_low_end.nif"
        "${POE_VFX_DIR}/cyclone_fire_end.nif"
        "${POE_VFX_DIR}/cyclone_fire_low_end.nif"
        "${POE_VFX_DIR}/cyclone_cold_end.nif"
        "${POE_VFX_DIR}/cyclone_cold_low_end.nif"
        "${POE_VFX_DIR}/cyclone_lightning_end.nif"
        "${POE_VFX_DIR}/cyclone_lightning_low_end.nif"
        "${POE_PACKAGE_DIR}/meshes/SkyrimPoE/vfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${POE_PACK_SOURCE_DIR}/core.json"
        "${POE_PACK_SOURCE_DIR}/tree.json"
        "${POE_PACK_SOURCE_DIR}/items.json"
        "${POE_RULES_PACK}"
        "${POE_PACKAGE_DIR}/SKSE/Plugins/SkyrimPoE/packs"
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        stamp --package "${POE_PACKAGE_DIR}" --esp-name SkyrimPoE.esp
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        wrap-tree --package "${POE_PACKAGE_DIR}"
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        manifest --package "${POE_PACKAGE_DIR}"
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        verify --release --package "${POE_PACKAGE_DIR}"
    # G1 계획 C2·C4: 팩·ESP가 고른 세대의 원천·장부와 같은지 본다.
    COMMAND "${Python3_EXECUTABLE}" -I "${POE_PACKAGE_STAMP}"
        sources --package "${POE_PACKAGE_DIR}"
    DEPENDS SkyrimPoE
    VERBATIM
)

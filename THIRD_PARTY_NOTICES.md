# 외부 코드·데이터의 출처와 조건

SkyrimPoE의 자체 소스 코드는 [GPL-3.0](LICENSE)과 [예외 조항](EXCEPTIONS.md)을 따릅니다. 아래 구성 요소는 각자의 조건을 따르며, 우리 예외 조항은 이들에게 적용되지 않습니다(결정 455). 라이선스는 2026-12-10에 각 구성 요소의 라이선스 파일로 확인했습니다.

## 모드 DLL에 들어가는 코드와 헤더

| 구성 요소 | 저장소 안 위치 | 쓰는 방식 | 조건 |
| --- | --- | --- | --- |
| [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) v16.4.0 (alandtse 외) | `external/CommonLibSSE-NG` (git 서브모듈) | 빌드 때 DLL에 정적 링크 | GPL-3.0-or-later와 모딩 예외·GPL-3.0 링크 예외 (`external/CommonLibSSE-NG/COPYING.txt`, `EXCEPTIONS.md`) |
| HDE64 (Hacker Disassembler Engine 64, Vyacheslav Patkov) | 빌드 때 CommonLibSSE-NG가 MinHook v1.3.4에서 받음(저장소에 없음) | CommonLibSSE-NG에 컴파일돼 DLL에 들어감 | BSD-2-Clause. 바이너리 재배포 때 저작권 고지를 함께 넣어야 함 |
| [TrueHUD](https://github.com/ersh1/TrueHUD) API 헤더 (ersh1) | `plugin/src/runtime/TrueHUDAPI.h` | 원본 `src/TrueHUDAPI.h`를 반입하고 `RequestPluginAPI`의 Windows API 호출만 CommonLibSSE-NG의 `REX::W32`로 바꿈(파일 머리말에 기록) | GPL-3.0 |
| Grid Inventory API 헤더 ([skypia0147-dev/grid-inventory](https://github.com/skypia0147-dev/grid-inventory), 커밋 `0700608`) | `plugin/external/GridInventoryAPI/GridInventoryAPI.h` | 헤더를 원문 그대로 포함 | GPL-3.0과 원 프로젝트의 모딩·링크 예외 (같은 폴더 `README.md`) |
| [Magelight UI](https://github.com/Severause/MagelightUI) API 헤더 (Severause) | `plugin/src/runtime/magelight/` | 헤더를 포함. Magelight UI 본체와 Ultralight 런타임은 배포하지 않음 | MIT (같은 폴더 `LICENSE`) |
| [SKSE Menu Framework](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API) API 헤더 (QTR-Modding, 커밋 `1dcb701`) | `plugin/external/SKSEMenuFramework/` | 헤더를 원문 그대로 포함. SKSE Menu Framework 본체는 배포하지 않음 | LGPL-2.1 (같은 폴더 `LICENSE`) |
| [nlohmann/json](https://github.com/nlohmann/json) (Niels Lohmann) | vcpkg 의존성(`plugin/vcpkg.json`) | 헤더 전용, 모드 코드가 직접 사용 | MIT |
| [spdlog](https://github.com/gabime/spdlog) (Gabi Melman) | vcpkg 의존성 | 모드 코드가 직접 로거를 구성하고 CommonLibSSE-NG도 사용. DLL에 정적 링크 | MIT |
| [{fmt}](https://github.com/fmtlib/fmt) (Victor Zverovich 외) | vcpkg 의존성 | spdlog·CommonLibSSE-NG를 통해 DLL에 들어감 | MIT. 컴파일 결과에 들어간 부분은 고지 없이 재배포할 수 있다는 선택적 예외가 있음 |
| [DirectXTK](https://github.com/microsoft/DirectXTK) (Microsoft) | vcpkg 의존성 | CommonLibSSE-NG를 통해 빌드에 들어감 | MIT |
| [DirectXMath](https://github.com/microsoft/DirectXMath) (Microsoft) | vcpkg 의존성 | CommonLibSSE-NG를 통해 빌드에 들어감(헤더 전용) | MIT |
| [rapidcsv](https://github.com/d99kris/rapidcsv) (Kristofer Berggren) | vcpkg 의존성 | CommonLibSSE-NG를 통해 빌드에 들어감(헤더 전용) | BSD-3-Clause |

vcpkg 패키지 목록은 2026-12-10 세대 1 빌드의 `vcpkg_installed`에서, HDE64는 같은 빌드의 `_deps/hde64-src/LICENSE.txt`에서 확인했습니다. 각 라이선스 전문은 그 파일들에 있습니다.

## 모드 DLL에 들어가지 않는 것

- 프로토타입 4의 `prototypes/04-passive-tree/plugin/src/PrismaUIApi.h`는 Prisma UI가 배포하는 `PrismaUI_API.h`("PrismaUI modder API - do whatever you want with it.")의 선언을 옮긴 것입니다. 본 모드는 Prisma UI를 쓰지 않습니다(결정 311).
- 프로토타입 2는 엔진의 근접 타격 함수의 주소와 인자를 [Precision](https://github.com/ersh1/Precision)(ersh1, GPL-3.0)의 소스에서 확인했습니다. 코드를 옮겨 오지는 않았습니다.
- 장비 탭의 3D 그림(`plugin/src/runtime/GearPictures.cpp`)은 엔진의 인벤토리 3D를 화면 밖에 그리는 순서를 [PlayerHub](https://github.com/B4lex/PlayerHub)(B4lex, GPL-3.0)의 소스에서 확인하고, AE 1.6.1170의 실행 파일과 대조했습니다. 코드를 옮겨 오지는 않았습니다.

## 게임 데이터

| 내용 | 위치 | 출처 | 권리·조건 |
| --- | --- | --- | --- |
| Path of Exile 2 0.5의 스탯 문장(영어)과 이름 | `data/packs/gen1/` | [Path of Building Community (PoE2)](https://github.com/PathOfBuildingCommunity/PathOfBuilding-PoE2) 0.23.1의 데이터 파일 | Grinding Gear Games |
| Path of Exile 2의 한국어 스탯 문장·이름·옵션 이름·희귀 이름 단어 | `data/packs/gen1/` | 카카오게임즈판 Path of Exile 2 클라이언트(0.5.5h)의 게임 표 | Grinding Gear Games |
| Path of Exile 2 1.0의 이름과 스탯 문장(영어·한국어), 수치 (1.0 개발판) | 배포 패키지의 `packs/`(저장소에 없음) | 트리는 Path of Building Community (PoE2) 0.25.0과 Path of Exile 2 클라이언트 1.0.1의 게임 표. 젬과 아이템은 위의 0.23.1 데이터에 클라이언트 1.0.1의 값을 반영 | Grinding Gear Games |
| 사이클론 스킬 데이터(세대 1이 빌려 씀) | `data/packs/gen1/core.json`, 1.0 개발판의 `packs/core.json` | [Path of Building Community(PoE1)](https://github.com/PathOfBuildingCommunity/PathOfBuilding) 2.68.1, Path of Exile 3.30. 1.0 개발판은 피해, 공격 속도, 비용을 Path of Exile 2 클라이언트 1.0.1의 값으로 바꿈 | Grinding Gear Games |
| Path of Exile 3.30의 스탯 문장(영어)과 이름 | `data/packs/gen0/` (PoE1 회귀 패키지용) | Path of Building Community(PoE1) 2.68.1의 데이터 파일 | Grinding Gear Games |
| 세대 0 패시브 트리의 한국어 문장과 이름 | `data/packs/gen0/tree.json` | 카카오게임즈판 Path of Exile 2 클라이언트의 스탯 설명·이름 중 같은 문장은 그 공식 문구, 나머지는 이 프로젝트가 직접 번역(결정 35·458) | 공식 문구는 Grinding Gear Games |

`data/poe2/rules-provenance.json`에는 규칙 근거로 게임 표 경로·행 ID·문장 해시만 남기고 원문 문장은 넣지 않습니다(결정 459).

This product isn't affiliated with or endorsed by Grinding Gear Games in any way. 이 모드는 Grinding Gear Games와 제휴하거나 승인을 받은 것이 아닙니다.

게임 팩에는 모드가 동작하는 데 쓰는 스탯 문장과 이름만 넣고, 스킬 설명이나 플레이버 같은 설명 산문은 넣지 않습니다(결정 453). PoB에서 뽑은 원천 팩과 게임에서 뽑은 표 전체는 저장소에 넣지 않습니다(결정 191).

## 직접 만든 에셋

| 내용 | 위치 | 만든 방법 |
| --- | --- | --- |
| UI 장식 이미지 | `ui/img/*.png` | 직접 만듦 |
| 스킬 이펙트 메쉬 | `data/vfx/*.nif` | `tools/vfx/build_vfx_nifs.py`로 생성. 스카이림 바닐라 텍스처는 경로로만 참조하고 파일은 넣지 않음 |
| 화염구의 폭발 텍스처 | `data/vfx/fireball_blast*.dds` | 직접 만듦. Blender의 기체 시뮬레이션을 `tools/vfx/blast/`의 스크립트로 구워 그림 |
| 스킬 소리 (1.0 개발판) | `data/sound/*.wav` | 합성과 CC0-1.0 녹음으로 만듦. 녹음의 출처는 `data/sound/README.md`에 있음 |
| 화염과 번개 주입 잔류물이 생기는 소리와 줍는 소리 (1.0 개발판) | `data/sound/`의 `remnant_fire_*.wav`, `remnant_lightning_*.wav`, `collect_fire_*.wav`, `collect_lightning_*.wav` | 위와 같은 재료에 ElevenLabs의 AI 생성음을 섞음. [ElevenLabs 효과음 약관](https://elevenlabs.io/sound-effects-terms)에 따라 생성음을 낱개 파일이나 효과음 모음으로 배포할 수 없음 |
| 많이 쓰는 새 스킬의 소리 가운데 생성음을 섞은 것 (1.0 개발판) | `data/sound/`의 `sand_burst_*.wav`, `smoke_screen_*.wav`, `gas_burst_*.wav`, `snipe_burst_*.wav`, `curse_despair_*.wav`, `wind_dance_*.wav`, `ghost_dance_*.wav`, `glory_ready_*.wav`, `parry_open_*.wav`, `armour_break_*.wav`, `comet_fall_*.wav`, `avatar_rise_*.wav`, `bomb_burst_*.wav`, `fire_burst_*.wav`, `fire_spray_*.wav`, `forge_slam_*.wav`, `infuse_spend_*.wav`, `oil_ignite_*.wav`, `collect_mana_*.wav`, `contagion_*.wav`, `shadow_burst_*.wav`, `shock_awe_*.wav`, `tornado_loop_*.wav`, `tornado_start_*.wav`, `blade_burst_*.wav`, `ground_break_*.wav`, `evis_open_*.wav`, `evis_dash_*.wav`, `eviscerate_*.wav`, `evis_end_*.wav`, `knife_throw_*.wav`, `firestorm_hit_*.wav` | 위와 같은 재료에 ElevenLabs의 AI 생성음을 섞음. 조건은 위 줄과 같음 |

## 스카이림 바닐라에서 파생된 배포물

배포 패키지에는 넣고 저장소에는 넣지 않습니다(결정 457). Creation Kit EULA의 게임 모드 조건(게임과 함께 쓰는 비상업 용도, 게임을 정식으로 산 사용자에게 배포)을 따릅니다.

| 내용 | 만드는 곳 | 바탕 |
| --- | --- | --- |
| 사이클론 회전 자세 애니메이션 클립 | `prototypes/03-cyclone-clip`의 스크립트로 로컬에서 생성 | 스카이림 바닐라 애니메이션의 한 프레임 |
| 스킬 동작 애니메이션 클립 (1.0 개발판) | `prototypes/03-cyclone-clip/gen_skill_motion.py`로 로컬에서 생성 | 스카이림 바닐라 애니메이션의 구간을 이음 |
| 지도 던전 플러그인 `SkyrimPoE_Maps.esp` | `tools/dungeon-clone/`으로 로컬에서 생성 | `Skyrim.esm`의 실내 던전 셀 |

THIS MATERIAL IS NOT MADE, GUARANTEED OR SUPPORTED BY ZENIMAX OR ITS AFFILIATES.

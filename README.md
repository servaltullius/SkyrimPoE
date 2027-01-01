# Dragonborn in Exile

스카이림 SE/AE에서 Path of Exile의 빌드·파밍·엔드게임을 구현하려는 SKSE 모드입니다. 기준 게임은 Path of Exile 2입니다(2026-11-24에 PoE1에서 바꿈). 공개 제목은 "Dragonborn in Exile"이고 내부 이름은 `SkyrimPoE`입니다.

Dragonborn in Exile is a work-in-progress SKSE mod that aims to bring Path of Exile style builds, loot and endgame to Skyrim SE/AE, now based on Path of Exile 2. There is no public release yet, and the documents are written in Korean.

## 지금 단계

**개발 중입니다. 공개 배포판은 없고, 세이브 호환을 약속하지 않습니다.**

- 본 모드는 `plugin/`(SKSE DLL), `ui/`, `esp/`, `data/packs/`에 있습니다. PoE1(3.30) 기준으로 6단계까지 구현했고, 지금은 7단계(PoE2 전환)를 진행 중입니다.
- 빌드는 `plugin/build.bat`입니다. 기본은 **세대 1(PoE2) 개발 패키지**이고, `build.bat gen0`은 예전 PoE1 내용을 담은 **세대 0 회귀 패키지**를 만듭니다. 배치는 `build.bat [gen0] deploy "<MO2의 mods 폴더>"`이고, 게임이 켜져 있으면 배치하지 않습니다.
- 한 모드팩(AE 1.6.1170)에서만 돌려 봤고, 다른 환경에서의 동작은 확인하지 않았습니다.
- `prototypes/`에는 위험 요소를 먼저 확인한 시험용 코드와 모드가 있습니다.
- 설계 문서에는 아직 정하지 않은 항목과 실행으로 확인하지 못한 가정이 남아 있습니다. 문서 안에서 `[확정]`, `[잠정]`, `[미정]`, `미확인`으로 구분해 적습니다.

### 게임 안 설정

[SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352)를 설치하면 게임 안에서 설정할 수 있습니다. 그 메뉴(처음 키 F1)의 **Dragonborn in Exile**에서 패널을 여는 키, 게임 중 표시가 나오는 때와 크기, 화면 배율을 바꿉니다. 치명타 시 시전이 일반 적에게서 얻는 에너지의 배율(1~20, 처음 값 10)도 여기서 바꿉니다. 메뉴 글꼴에 한글이 없으면 영어로 나옵니다. 한글로 보려면 `SKSEMenuFramework.ini`에서 `EnableKorean = true`로 바꾸세요.

표시의 자리는 패널 오른쪽 위 **화면 배치**에서 끌어서 옮깁니다. 바꾼 값은 `SKSE/Plugins/SkyrimPoE_User.json`에 저장되고 모든 세이브에 함께 쓰입니다. 이 파일을 지우면 `SkyrimPoE.ini`의 값으로 돌아갑니다. 프레임워크를 설치하지 않으면 단축키와 배율은 `SkyrimPoE.ini`에서 바꿉니다. 치명타 시 시전의 배율은 그 파일의 `[Meta] CritEnergyNormalMult`입니다. 프레임워크를 쓰다가 뺐다면 `SkyrimPoE_User.json`에 남은 값이 INI보다 먼저 쓰이므로 이 파일을 지우세요.

### Grid Inventory 선택 연동 (세대 1)

기본 장비·제작 화면은 자체 패널입니다. 확장 API v1(배지·툴팁·끌어다 놓기)과 두 반지 연동은 이 API를 제공하는 Grid Inventory 1.6.6 이상에서 지원합니다. SkyrimPoE는 Grid의 준비 메시지로 연동 여부를 감지하므로 1.6.6 이전 버전은 지원하지 않습니다.

SkyrimPoE는 확장 API v1을 통해 추적 장비의 희귀도와 가방 스킬 젬의 보조 소켓을 배지로 표시합니다. 원본 1.6.7은 배지만 조회합니다. 툴팁 줄과 끌어다 놓기를 사용하려면 두 콜백을 UI에 연결한 Grid 빌드가 필요합니다.

가방에서 화폐를 장비·주얼에, 감정 주문서를 봉인 토큰·미감정 주얼에, 보조 젬을 가방 스킬 젬의 빈 배지에 놓을 수 있습니다. 보조 젬은 앞쪽 빈 칸부터 채웁니다. 놓기를 수락하면 다음 게임 틱에 대상과 조건을 다시 확인해 거래하며, 취소되거나 실패하면 플레이 중 HUD로 알립니다. 상인·소매치기 화면에서는 플레이어 소유 아이템 사이의 제작이 차단되며, 다른 소유자의 아이템은 Grid의 기본 동작을 따릅니다. 번호 없는 일반 스택에도 설명이 있는 아이템은 툴팁을 표시합니다.

Grid는 **제공자를 하나만** 받습니다. 먼저 등록된 제공자가 있으면 Grid 로그에서 확인할 수 있습니다. 다른 제공자에게 양보하려면 게임 시작 전 `SkyrimPoE.ini`의 `[Grid] Enable=false`를 설정하세요. 놓기만 끄려면 `EnableDrops=false`를 사용하세요. Grid가 있으면 제공자 설정과 관계없이 Grid에서 두 반지를 착용합니다. 기존 가상 반지 2는 해제되며 실물은 가방에 있습니다. Grid를 제거했을 때 두 번째 반지가 착용된 상태라면 직접 벗긴 뒤 장비 탭에서 다시 장착하세요.

### SkyUI 아이템 툴팁 (세대 1)

인벤토리·상자(동료 거래 포함)·상인·선물 메뉴에서 장비나 젬, 화폐를 고르면 아이템 카드 옆에 PoE 설명이 뜹니다. 같은 줄에 묶인 장비나 젬은 최대 다섯 개까지 요약합니다. 상인 메뉴는 판매 탭의 내 물건과 구매 탭의 상인 물건(상인 물건 상자에 있는 것)까지 개체를 확인합니다. 선물, 검색 결과, 순정 메뉴에서는 종류 정보까지만 표시하며, 개체를 확인할 수 없는 장비·젬은 "PoE 정보를 확인하지 못함"으로 표시합니다.

다른 오버레이 툴팁과 겹치면 `SkyrimPoE.ini`의 `[Tooltip]`에서 `Placement=Row`로 목록 옆(선택 줄 높이)에 붙이거나 `Placement=Fixed`로 고정하세요. 고정 위치는 `FixedAnchor`(예: `TopRight`)와 안쪽 여백 `FixedX`·`FixedY`로 조정합니다. `MaxWidth`는 최대 폭입니다. `Enable=false`로 끌 수 있습니다. 자리나 선택을 점검할 때는 `Diagnostics=true`로 카드·목록·선택 줄 테두리를 표시합니다. 진단 레이어는 `DiagnosticsLayer=Hud` 또는 `Popup`입니다. (Calamity·DiabloRim·Socketing 같은 다른 어픽스·소켓 모드와의 동시 구동 호환은 지원하지 않습니다.)

감정하거나 제작한 매직·희귀 장비와 주얼에는 PoE식 이름이 붙습니다. 가방의 추적 스킬·메타 젬은 기본 이름에 레벨이 붙으며, 개명된 개체는 SkyUI에서 별도 줄로 나뉘고 미개명·보조 젬 등 한 줄에 묶인 항목은 툴팁 요약으로 비교할 수 있습니다. 세대 1은 실물 이름을 `.ess`에 저장하며, 마지막으로 붙인 장비·젬 이름과 희귀 단어는 SKSE 코세이브의 `ITEM` v4·`GEAR` v4·`GKEY` v3에 기록합니다. 소켓에서 뺀 희귀 주얼은 같은 희귀 단어를 유지합니다.

얼음 폭발, 여진, 전쟁 깃발, 석궁 스킬을 쓸 때 화면이 짧고 약하게 흔들립니다. 어지러우면 게임을 켜기 전에 `SkyrimPoE.ini`의 `[Camera] ShakeScale`을 `0.5`처럼 줄이거나 `0`으로 끄세요.

모드를 제거하려면 설치한 상태에서 안전 제거를 실행한 뒤 저장하고 종료하세요. 안전 제거는 플레이어 가방, 조회 가능한 영구·로드된 컨테이너(상자·동료·상인 상자), 바닥 참조에서 SkyrimPoE가 붙인 것으로 확인된 이름을 원복합니다. 직접 붙인 마법 부여 이름과 퀘스트·외부 모드 이름은 보존합니다(기존 앞뒤 `*`·`★` 표지도 보조적으로 유지하나 타 어픽스 모드와의 동시 구동 호환은 지원하지 않습니다). 언로드된 동적 참조, 해석할 수 없는 기록, 이름 소유권이 바뀐 개체는 물건에 표시 이름이 남을 수 있고 완료 메시지에서 원복하지 못한 수를 확인할 수 있습니다.

### 세대 1(PoE2) 개발 패키지의 한계

세대 1 패키지는 공개 배포 전 개발용이며 플레이 데이터는 PoE2 0.5를 유지합니다. [1.0 원본 비교](docs/검토/2026-12-12-P7-1차-비교.md)와 [전직 선택·저장·전투 시험](docs/검토/2026-12-12-P3-전직-구현.md)은 별도 비교본에서 진행했습니다.

- 작동하는 핵심 범위: PoE2 전투 규칙·패시브 트리·충전, 준비된 스킬/보조 젬 및 원본 스카이림 주문·근접·활 연결(방향 C), 전리품 드롭·봉인 토큰 감정·화폐 제작·호신부·패시브 주얼, 일반 웨이스톤 지도·부활·결투장(P6b 1단계), Grid 선택 연동 및 SkyUI 툴팁·개체 이름.
- 아직 없거나 미완료인 범위: 고유 아이템과 셉터 부여 스킬(1.0 뒤 P5-5b), 웨이스톤 어픽스·미감정 웨이스톤·몬스터 자연 승격(1.0 뒤 P6b 2단계), 해독 호신부의 중독 발동 경로(드롭 가중치 0), 사이클론의 PoE1 3.30 임시 데이터(1.0 뒤 교체 예정), 공개 배포용 마무리(P8).

### 세대 1에서 시작 젬 고르기

**스킬 및 젬**(기본 K)에서 장비나 익힌 투사체 주문에 맞는 기술을 선택하고, 효과를 비교한 뒤 **가방에 받기**를 누르세요. 새 기술은 빈 칸에 연결하고 이미 쓰는 기술은 남은 소켓에 추가할 수 있습니다. **나중에**를 눌러도 받은 젬은 가방에 남습니다.

유배자 2레벨부터 처음 받은 젬과 다른 보조를 하나 더 고를 수 있습니다. 첫 선택을 미루고 레벨이 올라도 두 기회 모두 남습니다. 구판에서 시작 젬을 이미 받은 기록이 있으면 추가로 지급하지 않습니다. `GiveStarterGems=false`로 시작 선택을 끌 수 있습니다.

새 캐릭터와 미수령 캐릭터의 시작 기록은 저장할 때 `STRT` v2를 사용합니다. **이전 DLL로 돌아가려면 변경 전 패키지와 같은 시점의 `.ess`·`.skse`를 함께 복원하세요.** v1 전용 DLL은 v2를 읽을 수 없습니다.

### PoE1 세이브를 세대 1 패키지로 열기 전에(백업)

- **세대 1 패키지로 PoE1(세대 0) 세이브를 불러오면 묻지 않고 바로 정리합니다.** 꽂혀 있던 젬·주얼·참은 가방으로 돌아오고, 레벨·경험치·패시브 트리·아틀라스 진행은 처음부터 시작합니다. 가방의 PoE1 물건은 지우지 않고 "(구판)" 표시로 남깁니다.
- 정리한 뒤 **저장하기 전까지는 원본 세이브 파일이 바뀌지 않습니다.** 되돌리려면 저장하지 말고 다시 불러오면 됩니다.
- 백업할 때는 세이브 폴더에서 **같은 이름의 `.ess`와 `.skse` 두 파일을 함께** 복사하세요. 한쪽만 있으면 복원되지 않습니다. MO2에서 프로필 전용 세이브를 쓰면 세이브 폴더는 `<MO2>\profiles\<프로필>\saves`입니다.
- PoE1로 돌아가려면 세대 0 패키지(`build.bat gen0 deploy "<MO2의 mods 폴더>"`)를 배치하고 백업한 세이브를 쓰세요. 세대 0 패키지는 세대 1 세이브를 **보존 모드**로 엽니다(모드 기록을 그대로 두고 모드 기능은 멈춤).
- 7단계 G1 이전에 빌드한 DLL은 세대 1 세이브의 새 기록을 알아보지 못해 보존하지 못합니다. 그 DLL로 세대 1 세이브를 열고 저장하지 마세요.

### 세이브 파일(`.ess`와 `.skse`)

- 모드의 기록(젬, 장비 옵션, 패시브 트리, 진행 상황)은 스카이림 세이브(`.ess`) 옆의 SKSE 세이브(`.skse`)에 있습니다. 세이브를 옮기거나 백업할 때는 **같은 이름의 두 파일을 항상 함께** 다루세요.
- `.skse`가 없으면 모드는 그 세이브를 모드를 처음 설치한 세이브로 보고 기록 없이 시작합니다. `.skse`에 있던 기록은 되살릴 수 없으니, 그 상태로 저장하기 전에 두 파일을 함께 갖춘 백업으로 되돌리세요.
- 세대 1 세이브의 시작 지급 기록이 없거나 손상되면, 모드는 그 세이브를 **보존 모드**로 엽니다(모드 기능을 멈춤). 기록 일부를 읽지 못했을 수 있으므로, 게임 안 안내대로 **그 슬롯에는 저장하지 말고** 다른 슬롯에 저장하거나 두 파일을 함께 갖춘 백업으로 되돌리세요.

## 폴더

| 경로 | 내용 |
| --- | --- |
| [작업 현황](docs/작업현황.md) | 현재 개발판, 마지막 검증과 다음 시험 |
| `docs/통합-설계서.md` | 지금의 설계. 무엇을 어떻게 만드는지 |
| `docs/설계-현황.md` | 결정 기록, 검증된 사실과 조사 근거, 미결정 사항 |
| `docs/7단계-*.md` | PoE2 전환 계획과 단계별 설계·계약 |
| `docs/넥서스-공개-문구.md` | 넥서스 모드 페이지의 제목, 비제휴 문구, AI 표시, 출처 크레딧 |
| `docs/영어-화면-계획.md` | 영어 화면을 만드는 방법과 순서(결정 575~578) |
| `docs/carbon-원본/` | 이전 도구(Gemini Carbon)가 쓴 설계서 원문. 참고용이며 알려진 오류를 그대로 담고 있음 |
| `docs/검토/` | 설계서에 대한 교차 검토 기록 |
| `plugin/` | 본 모드의 SKSE 플러그인(C++), 단위 시험, 빌드 스크립트 |
| `ui/` | 게임 안 화면(Magelight UI) |
| `esp/` | 모드 플러그인(ESP)과 폼 ID 장부. `esp/gen0/`은 세대 0 회귀 패키지용으로 얼려 둔 판 |
| `data/packs/` | 콘텐츠 팩 원천(`gen0/`, `gen1/`, 공용 `rules.json`) |
| `tools/` | 팩 생성·검사, 패키징, 게임 안 자동 시험(`autotest.ps1`) 도구 |
| `prototypes/01-cyclone-motion/` | 사이클론 회전 모션을 재생하는 두 방식의 비교 |
| `prototypes/02-skill-input/` | 강공격 입력에 채널링 스킬을 얹는 SKSE 플러그인(회전, 범위 타격, 치명타 시 발동) |
| `prototypes/03-cyclone-clip/` | 회전 자세 애니메이션 클립을 만드는 스크립트 |
| `prototypes/04-passive-tree/` | 패시브 트리를 Canvas 2D로 그리는 화면과 PoB 트리 데이터 변환 스크립트, 그것을 게임 안(Prisma UI)에 띄우는 플러그인 |
| `prototypes/05-item-identity/` | 아이템에 붙인 표시가 옮기기·버리기·장착·저장을 거쳐도 남는지 스스로 시험하는 플러그인 |
| `prototypes/06-projectile/` | 주문 없이 쏜 투사체가 무해한지, 적중을 알 수 있는지, 맞은 자리에서 다시 쏠 수 있는지(연쇄·분기·관통)를 스스로 시험하는 플러그인 |
| `prototypes/07-…`~`14-…` | 피해 측정, 주문 등록, 적 조사, 주 갱신, 던전 복제, 지도 실험 등 그 밖의 시험 |

각 프로토타입 폴더의 `README.md`에 동작 방식, 시험 방법, 시험 결과가 있습니다.

## 저장소에 없는 것

- 다른 사람이 만든 애니메이션 파일(HKX)과 그 복사본은 넣지 않았습니다. 프로토타입 1과 3을 그대로 재현하려면 해당 파일을 따로 구해야 합니다.
- Path of Exile의 게임 파일과, Path of Building·게임 클라이언트에서 뽑은 원천 데이터 전체는 들어 있지 않습니다. 다만 `data/packs/`의 게임 팩에는 모드가 동작하는 데 쓰는 스탯 문장과 이름이 들어 있습니다(아래 "알림"과 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
- 문서에 적힌 `G:\...` 같은 경로는 작업한 컴퓨터의 경로입니다. 사용자 이름은 `USERNAME`으로 바꿔 적었습니다.

## 라이선스

소스 코드는 [GPL-3.0](LICENSE)이고, CommonLibSSE-NG와 같은 모딩 예외와 GPL-3.0 링크 예외를 붙입니다([EXCEPTIONS.md](EXCEPTIONS.md)). 다른 사람의 코드·헤더·데이터의 출처와 조건은 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)에 있습니다.

프로토타입 2는 엔진의 근접 타격 함수의 주소와 인자를 [Precision](https://github.com/ersh1/Precision)(ersh1, GPL-3.0)의 소스에서 확인해 씁니다. 빌드에는 [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG)(alandtse, GPL-3.0-or-later와 모딩 예외·GPL-3.0 링크 예외)가 필요합니다. 프로토타입 1·3·4는 v9.0.2로 빌드했고 그 판은 이 저장소에 포함하지 않았습니다. 프로토타입 2·5(2026-11-19부터)와 6 이후는 아래의 v16.4.0으로 빌드합니다. 본 모드는 v16.4.0으로 빌드하기로 했고, 그 판을 `external/CommonLibSSE-NG`에 서브모듈로 두었습니다(`git submodule update --init external/CommonLibSSE-NG`로 받습니다).

본 모드 DLL은 [Magelight UI](https://github.com/Severause/MagelightUI)의 API 헤더(MIT, `plugin/src/runtime/magelight/`의 LICENSE)를 포함합니다. Magelight UI 자체(Ultralight 런타임 포함)는 함께 배포하지 않으며, 사용자가 따로 설치하는 선행 모드입니다. [SKSE Menu Framework](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API)의 API 헤더(LGPL-2.1, `plugin/external/SKSEMenuFramework/`의 LICENSE)도 포함하며, 프레임워크 본체는 배포하지 않습니다.

## 알림

- 이 프로젝트는 팬이 만드는 비공식 모드입니다. Grinding Gear Games와 제휴하거나 승인을 받은 것이 아닙니다. Path of Exile은 Grinding Gear Games의 상표입니다. This product isn't affiliated with or endorsed by Grinding Gear Games in any way.
- 게임 팩에 든 Path of Exile의 스탯 문장과 이름은 Path of Building Community(영어)와 카카오게임즈판 Path of Exile 2 클라이언트(한국어)에서 가져왔으며(PoE1 회귀용 세대 0 트리의 한국어는 카카오판 공식 문구와 이 프로젝트의 직접 번역), 그 권리는 Grinding Gear Games에 있습니다. 자세한 출처는 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)에 있습니다. 모드가 동작하는 데 쓰는 문장과 이름만 넣고, 스킬 설명이나 플레이버 같은 설명 산문은 넣지 않습니다.
- The Elder Scrolls V: Skyrim은 Bethesda Softworks의 상표입니다. 이 모드는 ZeniMax Media Inc.나 그 계열사가 만든 것이 아닙니다. THIS MATERIAL IS NOT MADE, GUARANTEED OR SUPPORTED BY ZENIMAX OR ITS AFFILIATES.
- 이 프로젝트로 수익을 내지 않습니다.
- 코드, 화면, 문서, 효과음의 대부분은 AI 도구(Claude, GPT, ElevenLabs)로 만들었습니다. 넥서스에 올릴 때의 표시는 [넥서스 공개 문구](docs/넥서스-공개-문구.md)에 있습니다.

# SkyrimPoE 패키지 검사

`plugin/CMakeLists.txt`의 `package_mod`는 빈 패키지 폴더에 파일을 모은 뒤 아래 명령을 순서대로 실행한다. 저장소 루트에서 직접 실행할 때도 같은 순서를 쓴다.

```powershell
python -I tools/package/stamp.py stamp --package "<패키지 폴더>" --esp-name SkyrimPoE.esp
python -I tools/package/stamp.py wrap-tree --package "<패키지 폴더>"
python -I tools/package/stamp.py manifest --package "<패키지 폴더>"
python -I tools/package/stamp.py verify --package "<패키지 폴더>"
```

빌드 ID는 스탬프 전 팩을 포함해 그 시점에 모인 파일의 상대 경로와 SHA-256으로 계산한다. `tree-data.js`는 스탬프를 찍은 트리 팩으로 만들고 최종 해시를 manifest에 기록한다.

`build.bat deploy`는 복사 뒤 `deploy-clean --package "<패키지 폴더>" --target "<모드 폴더>"`를 실행한다. 패키지와 배치 대상에 manifest가 있어야 정리를 시작한다. 두 관리 폴더의 목록 밖 파일을 삭제하고, 그 밖의 파일은 남겨 경로를 출력한다. 마지막으로 배치된 파일의 해시와 manifest를 확인한다.

<a id="play-profile"></a>
## 새 회차용 MO2 프로필

`play_profile.py`는 시험 프로필에서 저장과 백업, 지정한 모드를 빼고 새 프로필을 만든다. `--apply`가 없으면 결과만 보여 준다. 원본 프로필과 모드 폴더는 바꾸지 않고, 같은 이름의 프로필이 있으면 멈춘다.

```powershell
$mods = 'SPS Controls - DevBench Input', 'DevBench 1.41.0', 'houseCARL - TulliusNovelistTest', '[PoE Proto] 13 Dungeon Clone', 'CrashTester (dev test)', 'CalamityAffixes_MO2_v2.3.2-test-checks5_2026', 'SkyrimPoE 시험용 - CS 메뉴 키 Scroll Lock'
$off = $mods | ForEach-Object { '--off'; $_ }
python -B -I tools/package/play_profile.py --mo2-root 'G:/TAKEALOOK' --source 'TKL - MUNG ADDON - SPS Test' --name 'TKL - SkyrimPoE Play' --build-id '<빌드 ID>' @off
```

1. 개발판을 설치한 뒤 그 `manifest.json`의 빌드 ID로 미리보기를 한다. 모드를 갱신해 폴더 이름이 바뀌었으면 `$mods`도 고친다.
2. 없는 모드 폴더와 플러그인, 없거나 꺼진 마스터, 일반 플러그인 한도, 실제로 쓰이는 `SkyrimPoE.dll`이 개발판의 것인지, Magelight UI와 Open Animation Replacer, 켜 둔 개발판의 수와 빌드 ID 중 하나라도 맞지 않으면 만들지 않는다.
3. MO2 잠금을 잡고 게임과 MO2를 닫은 상태에서 `--apply`를 붙인다.

INI는 그대로 복사한다. 시험 프로필의 `bAlwaysActive=1`과 음량, 난이도도 따라가므로 필요하면 새 프로필에서 바꾼다. 마지막에 뺀 모드는 시험 중에 커뮤니티 셰이더 메뉴가 뜨지 않도록 메뉴 키를 Insert에서 Scroll Lock으로 옮긴 것이라, 빼면 새 프로필에서는 원래대로 Insert로 연다.

세대 0 팩은 Path of Building Community 2.68.1의 Path of Exile 3.30 데이터를 사용한다. Path of Exile의 게임 데이터 저작권은 Grinding Gear Games에 있다.

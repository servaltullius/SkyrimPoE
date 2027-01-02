# PoE2 원천 팩

저장소 루트에서 Python 3.11 이상으로 실행합니다. 추출기는 PoB 배포 파일을 읽고 Lua 함수와 수식은 실행하지 않은 채 기록합니다.

```powershell
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_5 --out data/poe2/raw/0.5 --summary data/poe2/0.5.summary.json
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_4 --game-version 0.4 --only tree --out data/poe2/raw/tree-0.4
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_5 --only tree --out data/poe2/raw/tree-0.5
python -I tools/poe2/diffraw.py --old data/poe2/raw/tree-0.4 --new data/poe2/raw/tree-0.5 --out data/poe2/raw/tree-diff.json --md data/poe2/raw/tree-diff.md
python -m pytest tools/poe2 -q
```

- `--ko`, `--summary`, `--md`는 선택 사항입니다. `--ko`는 번역 CSV 폴더를 읽는 옵션이지만, 남이 만든 번역 묶음은 넣지 않습니다(결정 35·458). 세대 1의 한국어는 카카오판 게임 표에서 옵니다(결정 214). `--game-version`의 기본값은 `0.5`입니다. `--only tree`는 `meta.json`과 `tree.json`을 만듭니다. `--allow-out-anywhere`로 시험용 임시 폴더에 쓸 수 있습니다.
- `meta.json`은 판과 스키마를 기록합니다. `sourceSha256`은 읽은 파일과 계산 모듈 다섯 개의 SHA-256, `pobManifestSha1`은 매니페스트에 있는 SHA-1입니다. 경로는 PoB 기준입니다. Windows에서 번역 폴더가 다른 드라이브에 있으면 `ko/파일명`으로 기록합니다.
- Lua 표는 `$table`의 `array`와 `fields`에 배열 원소와 키-값 쌍을 각각 선언 순서대로 담습니다. 실수 원문은 `$number`, 호출과 이름 참조는 `$call`과 `$name`, 함수는 `$function`과 시작 줄에 담습니다. `$binary`는 산술식의 연산자와 피연산자를 보존합니다.
- `gems.json`, `bases.json`, `misc.json`은 파일·키·값을 가진 항목 배열입니다. `duplicateOf`는 앞선 같은 젬 선언의 1부터 시작하는 순번입니다. 베이스의 `overrides`는 PoB 로드 순서에서 앞선 키를 덮는 경우입니다. 일반 유효 키는 로드와 덮어쓰기 처리 뒤 `runeforged`와 `hidden`을 제외해 셉니다.
- `skills.json`에는 스킬 대입 `entries`와 리소스 표 `fileReturns`가 있습니다. `tree.json`, `essences.json`, `questRewards.json`은 반환 표 전체, `mods.json`은 Mod 파일별 반환 표입니다. `uniques.json`은 긴 괄호의 원문 블록과 파일·순번·표시명·베이스를 기록합니다.
- `ko.json`은 파일별 두 열 번역과 `parseWarnings`를 담습니다. 엄격 모드 오류가 난 두 열은 기본 CSV 모드의 결과를 쓰고, 두 열이 아닌 레코드는 파일과 물리 줄 번호를 기록합니다.

## 판 비교와 1.0 반영

### 2026-12-12 비교본 재현

현재 세대 1 기준은 0.5입니다. [P7 1차 비교](../../docs/검토/2026-12-12-P7-1차-비교.md)에서 PoB 0.25.0에 새 트리와 옛 젬·장비 데이터가 섞인 것을 확인했습니다. 아래 명령은 보존한 게임 스냅숏을 읽고 비교본과 보고서를 로컬 `raw/` 아래에 다시 만듭니다. 기존 게임 스냅숏에 `extract_ggpk.py`를 다시 실행할 필요가 없습니다.

```powershell
$game05 = 'G:\poe\ggpk\out-0.5.5h'
$game10 = 'G:\poe\ggpk\out-1.0'
$pob05 = 'G:\poe\PathOfBuilding-PoE2-0.23.1'
$pob10 = 'G:\poe\PathOfBuilding-PoE2-0.25.0'
$raw05 = 'data/poe2/raw/0.5'
$raw10 = 'data/poe2/raw/1.0-preview-pob-0.25.0'
$name = 'data/poe2/raw/0.5-to-1.0-preview-pob-0.25.0'
$packs = @('--packs', 'data/packs/gen1', '--packs', 'data/packs/rules.json')
python -B -I tools/poe2/extract.py --pob $pob10 --tree-version 1_0 --game-version 1.0-preview --out $raw10 --summary "$raw10.summary.json"
if ($LASTEXITCODE) { throw '비교 원천 추출 실패' }
python -B -I tools/poe2/diffraw.py --old $raw05 --new $raw10 @packs --selection data/poe2/gem-effects.json --baseline data/poe2/id-baseline/gen1.json --out "$name.json" --md "$name.md"
if ($LASTEXITCODE) { throw '원천 비교 실패' }
python -B -I tools/poe2/diffinputs.py --old-raw $raw05 --new-raw $raw10 --old-pob $pob05 --new-pob $pob10 --old-game $game05 --new-game $game10 @packs --out "$name-inputs.json" --md "$name-inputs.md"
if ($LASTEXITCODE) { throw '외부 입력 비교 실패' }
```

0.24.0·0.25.0에서는 반환 함수 안의 `itemBases`와 `skills` 대입을 읽습니다. 문자열 키와 표 선언만 허용하며 Lua를 실행하지 않습니다. `SkillAssets.lua`의 반환 표와 `Misc.lua`의 `return data`는 따로 읽습니다. 옛 추출기가 스킬 로더를 `skills.json`의 `fileReturns`에 `$function`으로 남긴 경우 비교를 중단합니다. 해당 판의 원천 팩을 다시 추출합니다.

### P4 젬과 P5 장비의 1.0 비교 보고서

위 두 버전의 원천과 배포본이 필요합니다. 다음 명령은 [젬 재컴파일과 마나 비용](../../docs/검토/2026-12-12-P7-1차-비교.md#recompiled-gems), [장비의 첫 어픽스 후보](../../docs/검토/2026-12-12-P7-1차-비교.md#first-roll)를 대조합니다.

```powershell
python -B -I tools/compiler/preview_gems_poe2.py --old-pob $pob05 --pob $pob10
if ($LASTEXITCODE) { throw '젬 비교 실패' }
python -B -I tools/compiler/preview_items_poe2.py --old-pob $pob05 --pob $pob10 --old-game $game05 --game $game10
if ($LASTEXITCODE) { throw '장비 비교 실패' }
```

출력은 `data/poe2/raw/` 아래 `gems-1.0-preview-pob-0.25.0/review.json`과 `items-1.0-preview-pob-0.25.0/review.json`입니다. 같은 명령 끝에 `--check`를 붙이면 파일을 쓰지 않고 기존 결과와 바이트 단위로 대조합니다. 두 보고서의 `playable`은 항상 거짓입니다. 기존 팩과 ID 기준선은 유지합니다.

<a id="p3-preview"></a>

### P3 트리 1.0 형식 검증

`preview_tree_poe2.py`는 PoB 0.25.0의 `TreeData/1_0/tree.lua`를 [기준 클라이언트](#client-version)의 게임 표에 맞춥니다. PoB 0.25.0은 클라이언트 1.0.0에서 뽑은 것이므로, [`tree_update10.py`](../compiler/tree_update10.py)가 클라이언트의 트리 배치 파일로 노드를 더하고 빼고 옮기고 다시 잇습니다. 문구는 1.0.0과 기준 클라이언트의 설명문을 견주어 바뀐 줄만 바꿉니다. 바뀐 노드와 문구의 목록은 `source.json`의 `preview.clientUpdate`에 남습니다. 1.0.0 표인 `out-1.0`과 `out-1.0-tree`도 필요합니다. 기존 `skyrimpoe_tests.exe`가 필요합니다. 빌드 폴더가 다르면 `$tests`를 조정합니다. `--pob`과 `--game`으로 원본 위치를 지정할 수 있습니다.

```powershell
$tests = 'G:\skyrim-build\SkyrimPoE\build\release-msvc-14.44.35207\skyrimpoe_tests.exe'
python -B tools/compiler/extract_tree_game10.py --check
if ($LASTEXITCODE) { throw '1.0 트리 추가 표 대조 실패' }
python -B -I tools/compiler/choice_answers.py
if ($LASTEXITCODE) { throw '게임 원본 전직 정답 대조 실패' }
python -B tools/compiler/preview_tree_poe2.py --tests $tests
if ($LASTEXITCODE) { throw '1.0 트리 비교본 생성 실패' }
python -B tools/compiler/preview_tree_poe2.py --tests $tests --check
if ($LASTEXITCODE) { throw '1.0 트리 비교본 재현 실패' }
python -B tools/compiler/rebuild_tree_poe2.py --tests $tests --check
if ($LASTEXITCODE) { throw '0.5 기준 트리 재현 실패' }
$env:POE_PLUGIN_TEST_EXE = $tests
python -B -m pytest tools/compiler/test_preview_inputs.py tools/compiler/test_tree_preview.py tools/compiler/test_tree_poe2.py tools/compiler/test_tree_choices_ui.py tools/save/test_choice_trial.py -q
```

[P7 회귀 시험](../compiler/test_preview_inputs.py)은 위 비교본과 0.5 원천, 게임 표 두 판에서 전투 근거·젬 연결·장비 및 어픽스 변화를 확인합니다. [전직 정답](../../data/poe2/answers/p3-choices-1.0.json)은 기준 클라이언트의 게임 표로만 만듭니다. `choice_answers.py`는 기본적으로 대조만 하며 `--print`로 새 후보를 확인할 수 있습니다. 정답을 비교본에서 자동 갱신하지 않습니다. `skyrimpoe_tests.exe --check-choice-tree <source.json>`도 이 정답을 직접 읽습니다.

1.0 결과는 `data/poe2/raw/tree-1.0-preview-pob-0.25.0/`에만 씁니다. 처음에는 `extract_tree_game10.py`를 `--check` 없이 실행해 별도 폴더에 추가 표를 준비합니다. 이후 `--check`로 원본을 대조합니다. `review.json`의 `review.choiceEffects`와 `review.choicePrerequisites`에서 선택과 조건을 확인할 수 있습니다. `parsed.json`은 본 노드와 선택별 문구를 구별합니다. 문구 파싱, 경로 허용, 스킬 실행은 따로 확인합니다. [최초 형식 검증](../../docs/검토/2026-12-12-P3-트리-호환.md)과 [전직 구현·검증](../../docs/검토/2026-12-12-P3-전직-구현.md)에 지원 범위를 적었습니다.

`review.json`의 `chargeWindows`는 충전 소모 8초의 게임 표와 C++ 파서 대조에 사용한 기대값입니다. `support.fromPlayable.lostFull`에는 0.5에서 완전 지원이던 공통 ID 중 1.0에서 일부만 적용되거나 보류된 노드와 영향을 받는 변형이 기록됩니다.

[전투 패시브 8종](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-combat), [치명타 피해 보너스 4조건](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-critical), [관통 횟수별 명중 피해](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-pierce), [양손 효과 범위](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-two-hand-area), [최초 타격 피해](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-opening-blow), [최초 타격 치명타와 전투 조건](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-combat-windows)은 `test_tree_preview.py`에서 게임 표의 스탯 ID와 값을 C++ 결과에 대조합니다. 게임 표와 툴팁의 줄 순서가 달라도 같은 효과를 찾습니다. `--check-choice-tree`는 세 시작 경로 외에 전투 패시브 32개 경로의 할당·저장 왕복·회수도 확인합니다. 브라우저 시험은 대표 경로의 툴팁, [#2511 작렬](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-sundering)의 두 줄, #27999·#45777과 #11410·#61487, #28371·#60560·#29527의 한국어 설명, #1466·#61601의 일부 적용 표시를 확인합니다. #7344는 쉐도우와 몽크의 서로 다른 효과를 비교합니다. #5284는 PoB에 없는 최대 50%를 게임 표에서 대조하고 `pinnedBonus`에 게임 문구를 남깁니다. 한국어는 클라이언트 문구를 씁니다. #41210은 듀얼리스트의 ‘완전 무장’과 머서너리의 ‘튕겨 쏘기’를 각각 확인합니다.

`review.json`의 최상위 `support`에서 일반 경로 전체(`ordinaryPath`), 결정 213의 전투 스탯에 한정한 결과(`decision213OrdinaryPath`), 키스톤과 선택 효과를 각각 확인합니다. `choiceGrants`는 부여 출처, 서로 다른 스킬, 실행 경로를 지원하는 스킬을 따로 셉니다. 직접 부여 스킬은 `directGrants`에 있습니다. 집계는 컴파일된 지원 표시를 기준으로 하며 게임 재현 여부는 구현 기록에 따로 남깁니다.

`prepare_choice_trial.py`는 전용 게임 시험에만 사용합니다. 같은 빌드의 0.5 패키지와 C++ 시험 프로그램을 주고 별도 출력 폴더를 지정합니다. 일반 패키지와 라이브 모드 폴더에 비교본을 덮어쓰지 않습니다. `rebuild_tree_poe2.py`는 `--check`가 없으면 기존 0.5 정식 파일을 갱신합니다.

<a id="client-version"></a>
### 기준 클라이언트 올리기

1.0 개발판이 따르는 클라이언트의 판은 [`client_version.py`](client_version.py)의 `CLIENT_VERSION`입니다. 지금은 1.0.1입니다. 추출본은 판마다 새 폴더에 두고 옛 폴더는 지우지 않습니다. 옛 판과의 비교와 PoB 0.25.0의 문구 대조에 계속 쓰입니다.

판 번호가 그대로인 작은 패치도 표를 바꿀 수 있습니다. `Content.ggpk`는 패치를 받아도 크기와 수정 시각이 그대로일 수 있으므로 표를 다시 뽑아 바이트로 견줍니다. 지금의 추출본은 첫 1.0.1에서 뽑았고, 2026-12-24 오후의 [작은 패치](../../docs/검토/2026-12-12-P7-1차-비교.md#client-101-hotfix)와는 표 셋이 다릅니다. 새 클라이언트에서 `extract_tree_game10.py`를 `--check` 없이 실행하면 `gemeffects`와 `grantedeffectstatsets`의 해시에서 멈춥니다. 값이 바뀐 표가 우리 자료에 걸릴 때만 추출본과 해시를 함께 올립니다.

1. 클라이언트를 갱신한 뒤 `extract_ggpk.py`로 `G:\poe\ggpk\out-<판>`을 만듭니다. 명령은 아래 "1.0 클라이언트 갱신 당일" 1번과 같고 `--out`과 판 태그만 바꿉니다.
2. 무기·방패 표를 `out-<판>-equipment`에 뽑습니다. 파일마다 `poe_data_tools.exe --patch 2 --ggpk <Content.ggpk> cat data/balance/<이름>.datc64`의 표준 출력을 저장합니다. 이름은 `weapontypes`와 `shieldtypes`입니다.
3. `CLIENT_VERSION`을 올리고, C++의 [`kClientDataVersion`](../../plugin/src/core/TreeVersion.h)을 같은 값으로 맞춥니다.
4. 컴파일러가 멈추며 알려 주는 해시를 한 표씩 확인하고 바꿉니다. 해시를 바꾸기 전에 옛 추출본과 견주어 무엇이 바뀌었는지 봅니다. 트리 표와 젬 품질 표의 해시는 `extract_tree_game10.py`에 있고, 다 맞춘 뒤 이 도구를 `--check` 없이 실행하면 `out-<판>-tree`가 만들어집니다.
5. `choice_answers.py`와 `combat_answers.py`로 정답지를 대조합니다. 값이 달라졌으면 규칙부터 고칩니다.
6. [1.0 오프라인 통합 시험](#offline-bundle)의 순서로 다시 만들고 시험합니다. 노드 수는 `main.cpp`와 `prepare_choice_trial.py`에도 있습니다. 채택한 젬의 품질이 새 표와 다르면 `quality_game10.py`가 멈추며 젬과 새 값을 알려 줍니다. 그때는 값과 품질 설명을 함께 고칩니다.

### 1.0 클라이언트 갱신 당일

1. 클라이언트 갱신 전에 형식 2 추출기로 만든 0.5.5h 스냅숏 `G:\poe\ggpk\out-0.5.5h`를 기준으로 사용합니다. 갱신을 마친 뒤 새 클라이언트용 PoE2 DAT 스키마를 확보하고 새 판 태그를 확인합니다. 아래 예에서는 `G:\poe\ggpk\dl\schema-poe2-1.0.min.json`의 SHA-256을 표시하고 추출 매니페스트에 기록합니다.

   ```powershell
   $schema = 'G:\poe\ggpk\dl\schema-poe2-1.0.min.json'
   $game05 = 'G:\poe\ggpk\out-0.5.5h'
   $game10 = 'G:\poe\ggpk\out-1.0'
   $raw05 = 'data/poe2/raw/0.5'
   $raw10 = 'data/poe2/raw/1.0'
   $packs = @('--packs', 'data/packs/gen1', '--packs', 'data/packs/rules.json')
   if (-not (Test-Path -LiteralPath "$game05\extract-manifest.json" -PathType Leaf)) {
       throw '0.5.5h 추출 매니페스트를 찾을 수 없습니다.'
   }
   $manifest05 = Get-Content -Raw -LiteralPath "$game05\extract-manifest.json" | ConvertFrom-Json -ErrorAction Stop
   if ($manifest05.format -ne 2) { throw '형식 2의 0.5.5h 스냅숏이 필요합니다.' }
   $tag10 = Read-Host '확인한 새 클라이언트 판 태그 (poe2_production/tags/<판>)'
   if ($tag10 -cnotmatch '\Apoe2_production/tags/[0-9A-Za-z._-]+\z' -or $tag10 -ceq $manifest05.tag) {
       throw '0.5.5h와 다른 새 클라이언트의 판 태그를 입력해야 합니다.'
   }
   Get-FileHash -Algorithm SHA256 -LiteralPath $schema -ErrorAction Stop
   python -I tools/poe2/extract_ggpk.py --tag $tag10 --schema $schema --old-raw $raw05 @packs --out $game10
   if ($LASTEXITCODE -ne 0) { throw '1.0 GGPK 추출 실패' }
   ```

   추출기는 한국어 폴더를 읽도록 수정한 로컬 `poe_data_tools.exe`와 카카오 클라이언트의 `Content.ggpk`를 기본값으로 씁니다. 위치가 다르면 `--tool`과 `--ggpk`를 지정합니다. 현재 세대 1 팩이 읽는 영어·한국어 JSON 표는 `tables/data/balance/` 아래에, 각 표의 원본 DAT는 `dat/<가상 경로>`에, `stat_descriptions.csd`는 스냅숏의 맨 위에 둡니다. 마지막에 쓰는 `extract-manifest.json`에는 형식 판(`format: 2`), 도구·스키마 해시, GGPK 크기·수정 시각과 판 태그, 추출 파일과 원본 DAT의 SHA-256(`files`, `datFiles`)이 들어갑니다. 출력에는 기존 스냅숏 밖의 비어 있는 폴더나 새 폴더를 지정합니다. GGPK에서 찾지 못한 입력은 `missingFiles`에, 스키마 열 파싱 오류는 표 이름별로 `schemaErrors`에 기록합니다. 스키마 열 파싱 오류가 발생해도 얻은 JSON과 원본 DAT를 보존합니다. 목록에 있는 표의 추출이 실패하면 명령이 오류로 끝납니다.

2. PoB가 0.5일 때는 게임 입력부터 비교합니다. 세대 1 팩에 기록된 옛 해시와 0.5 게임 스냅숏을 대조한 뒤, 1.0 스냅숏과 비교합니다.

   ```powershell
   python -I tools/poe2/diffinputs.py --game-only --old-raw $raw05 --old-game $game05 --new-game $game10 @packs --out data/poe2/raw/0.5-to-1.0-game-inputs.json --md data/poe2/raw/0.5-to-1.0-game-inputs.md
   if ($LASTEXITCODE -ne 0) { throw '게임 입력 비교 실패' }
   ```

3. 1.0용 PoB가 나오면 새 원천 팩을 추출하고 두 보고서를 만듭니다. `$tree10`은 새 PoB의 `TreeData`에서 확인한 폴더명입니다. 외부 번역 CSV는 `--ko`로 넣지 않습니다(결정 35·458).

   ```powershell
   $pob05 = 'G:\poe\PathOfBuilding-PoE2-0.23.1'
   $pob10 = '<1.0용 PoB 폴더>'
   $tree10 = '<새 TreeData 폴더명>'
   python -I tools/poe2/extract.py --pob $pob10 --tree-version $tree10 --game-version 1.0 --out $raw10
   if ($LASTEXITCODE -ne 0) { throw '1.0 PoB 원천 팩 추출 실패' }
   python -I tools/poe2/diffraw.py --old $raw05 --new $raw10 @packs --selection data/poe2/gem-effects.json --baseline data/poe2/id-baseline/gen1.json --out data/poe2/raw/0.5-to-1.0.json --md data/poe2/raw/0.5-to-1.0.md
   if ($LASTEXITCODE -ne 0) { throw '원천 팩 비교 실패' }
   python -I tools/poe2/diffinputs.py --old-raw $raw05 --new-raw $raw10 --old-pob $pob05 --new-pob $pob10 --old-game $game05 --new-game $game10 @packs --out data/poe2/raw/0.5-to-1.0-inputs.json --md data/poe2/raw/0.5-to-1.0-inputs.md
   if ($LASTEXITCODE -ne 0) { throw '전체 입력 비교 실패' }
   ```

### 보고서 읽기

- `diffinputs.py`는 `game/mods.datc64.json` 양쪽의 `Id`가 유효할 때 `rows.usedAffixChanges`에 채택 어픽스의 변경 열이나 누락된 판을 기록합니다. 비교 범위는 `Stat1`~`Stat8`과 각 `Value`, `Level`, `GenerationType`, `Families`, `SpawnWeight_Tags`, `SpawnWeight_Values`입니다. 관련 없는 열이 추가돼도 이 목록에 넣지 않습니다.
- `diffraw.py`는 트리 노드의 `stringId`가 `name`과 같은 경우만 중복으로 처리합니다. 노드 자체의 빈 `stats`와 생략된 `stats`는 같게 봅니다. 선택지 안의 `stats`는 구분하고 `id`와 `effectId` 변경을 모두 의미 변경으로 봅니다.
- 베이스의 영문명 키와 `Metadata/…` 키를 비교할 때 표시명이 일대일이면 `matchBasis: displayName`과 양쪽 키를 남깁니다. 동명 그룹은 일반 집계에서 빼고 `kinds.bases.ambiguousNames`와 `triage.reopen.P5.ambiguousBaseNames`에 기록합니다. `adopted.baseKeyReview`는 값이 같은 경우까지 포함한 채택 ID 검토 목록입니다. 표시명끼리 연결한 결과는 게임 내부 ID와 별도로 대조해야 합니다.

`--packs`에는 폴더(바로 아래의 `*.json`)나 JSON 파일을 지정합니다. 여러 번 지정할 수 있고 같은 파일은 한 번만 읽습니다. `--selection`과 `--baseline`은 각각 선택 사항이며 `--packs`와 함께 사용합니다. `--md`는 JSON 보고서의 한국어 요약을 별도 파일로 씁니다.

`diffinputs.py`는 `diffraw.py`의 `adopted.uncoveredInputs`와 같은 목록을 사용합니다. 새 스냅숏은 형식 2 매니페스트와 모든 추출 표의 원본 DAT를 갖춰야 합니다. 옛 스냅숏은 매니페스트가 없는 예전 보존본 또는 형식 2를 지원합니다. 매니페스트가 있는 쪽은 기록된 파일과 SHA-256을 검증합니다. 서로 다른 스냅숏의 판 태그가 같거나 `missingFiles`에 적힌 파일이 스냅숏에 실제로 있으면 비교가 실패합니다. 옛 파일이 누락되거나 팩이 기록한 SHA-256과 다르면 `baselineMismatch`를 먼저 표시합니다. 옛 해시가 일치한 뒤 `missingFiles`에 기록된 입력은 `absentInGgpk`로 표시합니다. 논리 경로에 대응하는 뿌리를 찾지 못하면 `unresolved`, 나머지는 입력 상태에 따라 `unchanged`, `changed`, `missing`으로 표시합니다.

양쪽에 원본 DAT가 있으면 JSON과 원본 해시를 함께 비교합니다. 원본이 바뀌고 JSON이 같거나 양쪽 중 어느 한쪽에 표의 스키마 적용 오류가 기록돼 있으면 `schemaSuspect`를 표시하고 동일한 해시여도 변경으로 집계합니다. 스키마 오류는 도구가 기록하는 표 이름을 기준으로 연결합니다. 한쪽 원본을 사용할 수 없는 표에는 `jsonOnly`를 표시합니다. `newFiles`에는 기록된 PoB 입력과 같은 폴더의 새 파일과 `Data/StatDescriptions/`의 새 하위 파일이 나옵니다. 기존 스탯 설명보다 우선 읽힐 수 있는 새 파일에는 `shadows`가 붙습니다.

게임 표의 행은 빌더가 쓰는 키로 맞춥니다. 키가 정의되지 않았거나 어느 한쪽에서 키 누락·중복이 있으면 행 차이 집계에 1부터 시작하는 행 번호를 쓰고 `keyReason`에 사유를 기록합니다. `usedKoreanNameChanges`는 이 경우에도 빌더의 키를 사용하며 중복 키에는 마지막 선언의 한국어 표시값을 비교합니다. 텍스트의 줄 내용은 중복 횟수까지 세고, 한 줄 교체는 추가 1·삭제 1로 표시합니다. 스탯 설명 ID는 읽을 수 있는 CSD·Lua 설명 블록에서 뽑습니다. 보고서의 `rebuildCommands`는 입력을 읽은 팩의 재생성 명령입니다. 실제 1.0 팩 재생성에는 빌더의 판 고정과 새 데이터 구조를 함께 검토해야 합니다.

#### diffraw.py JSON

| JSON 필드 | 내용 |
| --- | --- |
| `kinds` | 종류별 분류 건수와 항목의 원천 키, JSON 포인터. 배열 위치는 1부터 셉니다. 중복 키는 마지막 선언부터 맞추고 이전 선언에는 `occurrenceFromEnd`를 붙입니다. `possibleRename`은 기존 지문이 일치하는 삭제·추가 쌍입니다. |
| `sources` | 원천 SHA-256 변경·추가·삭제 경로 및 동일 건수. `modules`는 같은 집계를 계산 모듈에 한정한 값입니다. 모듈에 변경·추가·삭제가 있으면 `reopen.P2`가 참입니다. 한쪽 메타 파일이 없으면 `available`이 거짓입니다. |
| `missingFiles` | `questRewards.json` 또는 `ko.json`이 한쪽 팩에만 있으면 해당 파일과 보유한 쪽을 기록합니다. 두 원천이 있는 파일의 행을 대조합니다. |
| `candidates` | 지문이나 종류별 이름·계열 등 근거로 이어진 원천 키의 묶음. `shape`의 출발 수는 `removed`와 `kept`, 도착 수는 `added`와 `kept`를 더해 셉니다. |
| `adopted` | `--packs` 사용 시 해소된 원천 키 수, 미해소, 빌린 콘텐츠와 새 원천 후보, 미매핑 출처, 옛 원천 해시 목록에서 확인할 수 없는 외부 입력, 바뀐 채택 키와 대응 후보. `pendingReferences`는 젬의 `ref` 전용 참조와 새 팩의 스킬 키 존재 여부(`inNew`)입니다. `baselineCheck`는 종류별 팩·기준선 ID 수와 양쪽 차이를 표시합니다. |
| `triage` | `--packs` 사용 시 1.0 반영 절차 8장 4번의 세 묶음. `numericOnly`는 수치·배치 변경, `reopen`은 마일스톤별 의미 변경·의미 검토·추가·삭제와 P2의 계산 모듈 경로입니다. `ourIds`는 채택 ID에 걸린 의미 변경·의미 검토·삭제, 새 필수 스탯 키·스탯 키 제거·statSet 증감, 새 원천이 생긴 참조를 표시합니다. 마크다운에는 항목별 변경 경로(최대 3개)와 적용된 의미 검토 규칙이 나옵니다. |
| `migrationInput` | `--packs`와 `--baseline` 사용 시 대응표 형식, 출발·목표 세대, 종류별 출발 ID 수, 결정이 필요한 출발 ID와 유지 후보 수. `needsDecisionReasons`는 ID별 검토 사유를 보여 줍니다. 빌린 항목, 미해소 원천, 팩에 빠진 기준선 ID와 새 원천이 생긴 참조도 검토에 포함합니다. 노드 ID는 대응표 규격에 맞춰 십진 문자열로 표시합니다. |

클래스는 이름으로, 전직은 전직 ID로 비교합니다. 클래스 배경은 비교에서 제외하고 전직 배경은 배치 변경으로 봅니다. 트리 노드와 `options/*`의 좌표·배치와 그림·설명문은 배치 변경으로 봅니다. 트리의 `skill`·`unlockConstraint`·`options/*/id`는 숫자 참조의 변경도 의미 변경으로 봅니다. 노드 스탯 문장은 `stats`와 변형 노드의 `options/*/stats` 모두 트리 컴파일러의 방식으로 숫자를 가려 비교합니다. 퀘스트 보상은 배열과 정수 키 필드로 선언된 행을 모두 읽으며 키는 `[Act, Area, Info]`입니다. 고유 아이템 키는 `[표시명, 베이스]`입니다. 한국어는 파일명을 건너뛰고 영문 원문으로 맞춥니다. 원문에 번역이 여러 개면 마지막 번역을 쓰며 `kinds.ko.conflicts`에 판별 충돌 원문 수를 기록합니다.

항목 분류의 우선순위는 `meaningChange`, `semanticReview`, `numericChange`, `layoutChange`, `unchanged` 순서입니다. `semanticReview` 배열에는 자격·상한·저장값 등의 검토 경로와 규칙이 들어갑니다. `constantCap`은 캐릭터·게임·몬스터 상수 표에서 상한·허용량·시작 레벨에 해당하는 키에 적용합니다. 어픽스(룬의 부위별 문장 포함), 고유 아이템, 퀘스트 보상(`Stat`, `Options`), 번역의 문장은 숫자를 가릴 때 중괄호 토큰과 색상 코드를 보존합니다. 고유 아이템은 줄 경계와 `Implicits` 개수도 보존합니다. 트리의 패시브 포인트 지급량, 어픽스와 고유 아이템의 범위, 퀘스트 보상량에는 의미 검토 규칙이 적용됩니다.

`--selection`을 주면 `adopted.selection`에 바뀐 채택 스킬의 statSet과 스탯 키를 기록합니다. 스탯 키에는 `stats`, `constantStats`와 참인 `baseFlags` 키가 포함됩니다. `addedKeys`의 키는 기본 `required`이고 기존 규칙이 있는 추가 키는 `addedKeysWithRule`에 표시됩니다. `selectedRemoved`에는 사라진 명시 선택 키와 사라진 명시 선택 statSet 번호가 들어갑니다. `statSetAdded`와 `statSetRemoved`는 statSet 단위 증감을 표시합니다.

남아 있는 키는 해당 근거를 옛 팩에서 혼자 가질 때 분할 원천으로, 새 팩에서 혼자 가질 때 병합 목적지로 묶을 수 있습니다. 중복 키의 앞선 선언은 `kinds`에서 확인할 수 있고, 후보와 재검토 집계에는 마지막 선언을 반영합니다. `adopted.uncoveredInputs`에는 원천 해시가 없는 PoB `StatDescriptions`나 게임 표(`data/balance/*`, `ggpk/*` 등)가 나타납니다. 젬 스탯 설명의 변경은 젬 컴파일러를 다시 돌릴 때 ID 기준선의 의미 지문이 검출합니다. 한국어 표시명(`ggpk/ko`)은 `diffinputs.py`에서 확인합니다.

후보와 `migrationInput`을 검토해 대응을 확정하고 `data/migrations/README.md` 형식으로 대응표를 작성할 수 있습니다. 대응표 작성과 적용, 환불은 별도 절차입니다.

`data/poe2/raw/`의 원천 팩과 비교 보고서는 로컬에 둡니다. 공개 저장소에는 도구와 판·개수·해시만 담은 `*.summary.json`을 넣습니다. PoB 데이터의 권리는 Grinding Gear Games와 해당 배포본의 권리자에게 있습니다.

<a id="art-reference"></a>
## 원작 이펙트와 소리 참고

젬 하나의 원작 연출을 숫자로 요약합니다. 층마다 시작 시각, 수명, 개수, 색과 크기의 변화를 적고 소리는 이름, 음원 수, 길이만 적습니다. 어떤 파일이 어느 젬의 것인지는 `data/poe2/art-reference.json`에 있습니다. 대조 결과는 [원작 연출 대조](../../docs/검토/2026-12-22-원작-연출-대조.md)에 있습니다.

```powershell
python tools/poe2/art_reference.py gem.IceNova
python tools/poe2/art_reference.py gem.IceNova --curves
python tools/poe2/art_reference.py --all --out G:/skyrim-build/poe2-asset-lab/skill-notes-20261222
```

추출본은 저장소 밖에 있어야 하고 `--raw`와 `--audio`로 위치를 바꿀 수 있습니다. `--out`은 저장소 안의 폴더를 거부합니다. 빠진 파일이 있으면 이름을 알리고 종료 코드 1을 냅니다.

효과음 묶음은 추출본에 없습니다. 새 묶음이 필요하면 `poe_data_tools`의 `cat`으로 하나씩 꺼냅니다. `extract`는 드라이브 최상위에 파일을 쓰므로 쓰지 않습니다. 아래는 Git Bash 명령입니다.

```bash
MSYS_NO_PATHCONV=1 /g/poe-build/ggpk/target/release/poe_data_tools.exe --patch 2 \
  --ggpk-raw "F:/Kakaogames/Path of Exile2/Content.ggpk" \
  cat '/fmod/desktop/four_icenova.bank' > G:/skyrim-build/poe2-asset-lab/skill-audio-20261222/four_icenova.bank
```

<a id="client-trial"></a>
## 1.0 클라이언트 비교 재현

저장소 루트와 PowerShell 7.4 이상에서 실행합니다. 로컬 클라이언트 추출본과 빌드된 시험 실행 파일이 필요합니다. 경로는 설치된 빌드에 맞춥니다. 두 JSON은 판정 근거를 포함하는 로컬 검토용입니다. 보고서의 수치와 한계는 [P7 검토](../../docs/검토/2026-12-12-P7-1차-비교.md#client-trial)에 있습니다.

```powershell
$build = 'G:/skyrim-build/SkyrimPoE/build'
$tests = "$build/release-msvc-14.44.35207/skyrimpoe_tests.exe"
python -B tools/poe2/combat_answers.py
python -B tools/compiler/preview_gems_poe2.py --client10 > "$build/client-gems.json" && & $tests --compare-support-types "$build/client-gems.json"
python -B tools/compiler/preview_items_poe2.py --client --stdout > "$build/client-items.json"
python -B tools/compiler/extract_tree_game10.py --check
python -B -I tools/compiler/choice_answers.py
python -B tools/compiler/preview_tree_poe2.py --tests $tests --check
python -B tools/compiler/rebuild_tree_poe2.py --tests $tests --check
```

젬 비교 시 로컬 PoB 0.26.0과도 대조하려면 리디렉션 앞에 `--compare-pob026`을 추가합니다. 젬·장비 도구의 단독 `--check`는 기존 PoB 0.25.0 비교본 재현에 사용합니다. 시험 실행 파일은 메모리에서만 기본 스킬 유형을 바꿉니다.

<a id="offline-bundle"></a>
## 1.0 오프라인 통합 시험

위의 `$tests`와 같은 실행 파일을 사용합니다. 0.5 원본·클라이언트 0.5.5h와 [기준 클라이언트](#client-version)의 추출본, 검증한 트리 비교 입력이 필요합니다. 장비 비교는 무기·방패 표를 추출 폴더 옆의 `out-<판>-equipment/`에서 읽고 고정된 해시로 검사합니다. 설치된 클라이언트는 패치마다 바뀌므로 읽지 않습니다. 첫 두 명령은 외부 빌드 폴더에 `trial-gems.json`과 `trial-items.json`을 씁니다. 기존 트리 비교본이 없다면 먼저 `preview_tree_poe2.py --tests $tests`로 생성합니다.

```powershell
python -B tools/compiler/compile_gems_game10.py
python -B tools/compiler/compile_items_game10.py
python -B tools/poe2/client_trial.py --tests $tests
python -B tools/compiler/check_client_ids.py
python -B tools/poe2/client_trial.py --tests $tests --check
python -B tools/compiler/check_client_ids.py --check
```

`client-trial.json`은 네 입력을 조립해 네이티브 시험을 통과한 뒤에만 기록합니다. `trial-ids.json`은 통합본의 해시, 바뀐 ID와 선택 연결, 젬 실물 폼과 1.0에서 필요한 이름·모델 변경 전후 값을 기록합니다. 실제 ESP를 변경하지 않습니다. 두 파일은 시험 전용이며 패키지 폴더에 넣지 않습니다. `POE_PLUGIN_TEST_EXE` 환경 변수에 시험 실행 파일 경로를 지정하고 `python -B -m pytest tools/poe2/test_client_trial.py`를 실행하면 혼합 입력 거부도 확인합니다.


<a id="dev-package"></a>
### 1.0 개발판 만들기

이 사본은 기존 62종에 [첫 17종](../../docs/검토/2026-12-29-개발판-젬-17종.md)과 [후속 64종](../../docs/검토/2026-12-30-개발판-추가-젬-64종.md)을 더한 143종을 등록합니다. 이 중 139종을 사용할 수 있습니다. 기본 빌드의 0.5 목록에는 이 81종이 없으므로 [1.0 오프라인 통합 시험](#offline-bundle)을 거쳐 개발판을 생성해야 합니다. 새 개발판 젬은 `check_client_ids.py`의 고정 FormID와 `GemForms.h`의 키를 대조합니다. 기존 0.5 젬 장부는 갱신하지 않습니다. 아래 절차로 생성한 개발판에서 `--check-dev-package`가 미가공 젬 등급, 새기기, 입력 배정, 장착과 저장 복원을 함께 검사합니다. [젬 시연](#showcase)에는 새 젬을 전부 넣었으며 [첫 묶음의 시험 조건](../../docs/검토/2026-12-29-개발판-젬-17종.md#verify)과 [후속 묶음의 확인 범위](../../docs/검토/2026-12-30-개발판-추가-젬-64종.md#verify)를 나눠 기록했습니다.

[화살비](../../docs/검토/2026-12-12-P7-1차-비교.md#rain-10), [우박폭풍 탄환](../../docs/검토/2026-12-12-P7-1차-비교.md#hail-10), [원소 착취](../../docs/검토/2026-12-12-P7-1차-비교.md#infusion-10), [돌발](../../docs/검토/2026-12-12-P7-1차-비교.md#snap-10)과 전쟁 깃발·저격수의 징표·영혼 공물·파편 탄환은 1.0 전용입니다. 기존 54개 젬 폼을 유지하고 개발판 ESP에만 발사 모션 전역 변수 0x94A, 젬(MISC) 0x948·0x949·0x94B~0x950, [토템 설치와 포대](../../docs/검토/2026-12-29-패시브-첫-묶음.md#use)(SPEL 0x951·NPC_ 0x952), [스킬 소리](../../docs/검토/2026-12-22-원작-연출-대조.md#sound-517)(SNDR 0xA00부터)를 넣습니다. 원본 ESP와 장부는 수정하지 않습니다. 추가 젬 폼은 첫 묶음 0x953~0x963과 후속 묶음 0x964~0x9A3입니다. 개발판은 젬 143개와 석궁 26종의 장전 시간을 포함해 다시 생성합니다.

별도 사본에서는 첫 빌드 전에 `POE_PLUGIN_BUILD_ROOT`로 사본 전용 루트를 정합니다. 빌드와 오프라인 통합 시험, 개발판 패키지에서 같은 값을 쓰세요. 루트 아래의 `build/`에 시험용 자료와 빌드 결과가, `package/`에 비교판이 놓입니다.

소리 폼은 [`data/sound/cues.json`](../../data/sound/cues.json)의 순서대로 만들고, 같은 폴더의 `<id>_<번호>.wav`를 패키지의 `sound/fx/SkyrimPoE/`에 넣습니다. 표에 있는데 파일이 없거나, 표에 없는 파일이 있거나, 44.1kHz 16비트 모노가 아니면 개발판을 만들지 않습니다.

`plugin/build.bat gen1`과 [오프라인 통합 시험](#offline-bundle)을 마친 뒤 같은 빌드의 실행 파일을 사용합니다. 회오리바람 자세의 클립 85개는 빌드할 때 묶이므로 [자세 생성기](../../prototypes/03-cyclone-clip/README.md)를 먼저 돌립니다. 자세가 없으면 빌드는 경고만 하고 회전 자세 없이 묶습니다. 모션용 `$stockData`는 로컬 Skyrim Data 폴더, `$motionGen`과 `$hkxc`는 [모션 제작 환경](../../prototypes/03-cyclone-clip/README.md)의 도구 폴더와 변환기 실행 파일입니다. 개발판은 자체 제작한 3인칭 발사 HKX 6개의 SHA-256을 대조합니다. 모션 원천이 바뀌면 발사·장전 이벤트, 뼈와 자세를 다시 검수한 뒤 개발판 해시를 갱신합니다. 다음 명령은 게임이나 MO2를 실행하지 않습니다.

```powershell
# 최초 생성 시 로컬 도구 경로를 지정한다. 기본 생성 폴더와 원본 파일은 배치하지 않는다.
python -B prototypes/03-cyclone-clip/gen_rain_release.py --archive "$stockData/Skyrim - Animations.bsa" --motion-gen "$motionGen" --hkxc "$hkxc" --out "G:/skyrim-build/SkyrimPoE/build/rain-motion"
python -B tools/vfx/build_vfx_nifs.py --check
python -B tools/package/dev10.py --tests $tests
python -B tools/package/dev10.py --tests $tests --check
```

출력은 외부 빌드 폴더의 `package-1.0-dev-<빌드 ID>`입니다. 같은 경로가 있으면 덮어쓰지 않고 전체 파일과 재생성된 목록을 대조합니다. 출력된 경로를 `POE_DEV_PACKAGE` 환경 변수로 지정하고 `python -B -m pytest tools/package/test_dev10.py`를 실행하면 패키지에 들어간 트리, 세 직업의 시작 경로, 택티션을 비롯한 여섯 전직의 경로와 파일 교체 거부를 확인합니다. 일반 배치나 공개용 검사는 개발판을 거부합니다. 기존 캐릭터에는 사용하지 않습니다. Armoured Vest와 Tribal Bow 외에 [방어구·철퇴·활·석궁 14종](../../docs/검토/2026-12-12-P7-1차-비교.md#fixed-gear)도 고정 효과를 교체하면서 저장하는 값의 개수가 달라졌습니다. 후속 전환에서도 [강화 강타 철퇴 세 종류와 모닝스타](../../docs/검토/2026-12-12-P7-1차-비교.md#gear-effects-10), [챔피언 흉갑](../../docs/검토/2026-12-12-P7-1차-비교.md#gear-blackfire-10)에 굴림값이 하나씩 추가됐습니다. 검은불 석궁은 추가 굴림값이 없습니다. 같은 판의 다른 빌드는 자동 차단되지 않으므로 [개발판별 새 시험 저장](../../docs/검토/2026-12-12-P7-1차-비교.md#channel-rate)을 사용합니다.

<a id="dev10-game"></a>
### 1.0 개발판 새 게임 시험

[결정 501의 첫 시험](../../docs/검토/2026-12-12-P7-1차-비교.md#dev10-game)은 새 게임부터 저장 복원까지 스스로 돕니다. 모드 목록이 띄우는 확인 창만 넘겨 주면 됩니다. 아래 명령은 준비할 내용만 보여 줍니다. 표지를 쓰거나 게임을 시작하지 않습니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only dev10 -OutSave dev10_2026121801 -WhatIf
```

1. 실제 배치·실행 승인 후 공용 잠금을 잡고 게임이 꺼진 상태에서 분리된 시험 프로필과 저장 위치를 확인합니다. 위에서 검증한 개발판 한 벌만 사용합니다. 일반 배치 명령은 개발판을 거부합니다. `GiveStarterGems=true`를 유지합니다.
2. `-Action status`로 다른 시험의 표지를 확인합니다. `dev10_` 뒤에 숫자 1~12자리를 붙여 **매번 새 이름**을 씁니다. `.ess`와 `.skse`가 모두 없어야 합니다. 입력 저장은 받지 않습니다. 실행 직전에만 위 명령에서 `-WhatIf`를 빼고 준비한 뒤 MO2에서 SKSE를 실행합니다. 기본 제한은 1,800초이고 `-TimeoutSec`으로 7,200초까지 늘릴 수 있습니다.
3. 게임이 뜬 뒤에는 모드 목록이 띄우는 확인 창만 넘깁니다. 시험은 이 창을 누르지 않아서, 그대로 두면 `showcase: CustomMenu 닫기 요청` 뒤에서 멈춥니다. SPS Test에서는 환영 인사와 MCM 안내가 뜹니다. devbench의 `menu` 도구로 `action=describe`에서 단추를 읽고 `action=accept index=N`으로 누릅니다. 연출 장면도 같습니다. 그 밖에는 건드리지 않습니다. 시험이 새 게임에 들어가 캐릭터 생성 창을 닫고 [연출 장면](#showcase)과 같은 야외로 옮깁니다. 활을 들고 스킬 패널을 연 뒤 시작 젬 화면의 버튼과 같은 명령으로 **다중 사격**을 받아 활 발사에 연결합니다. 유배자 2레벨로 올려 **관통**도 같은 칸에 연결합니다. 한 줄로 세운 표적 둘에 활을 쏩니다.
4. 추가 화살과 관통을 확인하면 표적을 치우고 한 번 저장합니다. 같은 슬롯을 불러와 패널을 검사하고 게임을 종료합니다. 2레벨은 처치 대신 같은 경험치 계산으로 올리므로 처치 경험치와 화면 클릭은 이 시험이 보지 않습니다.
5. `.\tools\autotest.ps1 -Action report`로 **이번 실행의 빌드 ID와 슬롯**을 먼저 확인합니다. `D10_0`부터 `D10_7`까지 통과하고 종료 직전 보호 검증을 거쳐 `PASS=8/8 FAIL=0 WARN=0 RESULT=PASS`가 있어야 성공입니다. 빌드가 다르거나 표지를 소비하지 못하면 시험을 시작하지 않으므로 이전 보고서를 채택하지 않습니다. 시험 저장 쌍은 남깁니다. 시험 환경을 복원한 뒤 잠금을 해제합니다.

<a id="showcase"></a>
### 연출 장면 보기

새 게임으로 들어가 화이트런 서쪽 감시탑 근처의 평평하고 트인 땅에서 스킬 연출을 차례로 보여 주고 끝납니다. 모드 목록이 띄우는 확인 창 말고는 조작할 것이 없습니다. 낮의 3인칭과 1인칭, 밤의 3인칭과 1인칭 순서입니다. 주문 7종과 화살비·우박폭풍 탄환, 스킬 없는 볼트는 실제로 시전하고 쏩니다. 돌발은 표적 둘을 얼려 두고 시전해 동결을 소모하는지 봅니다. 역병의 전령은 중독 둘을 건 적의 처치 처리를 불러, 거리가 다른 적 넷 가운데 가까운 셋에게만 둘씩 옮는지 셉니다. 적을 실제로 죽이지는 않습니다. 회오리바람은 한손 검과 쌍수로 적 하나를 실제로 베어 피해를 잽니다. 주입 잔류물은 화염, 냉기, 번개를 실제로 떨어뜨리고 주워 그 소리를 들려줍니다. 저마다 하나씩 띄엄띄엄, 그리고 셋을 0.3초 간격으로 냅니다. 나머지는 배포 코드의 연출 함수를 피해 반경에 맞춰 부르며, 그쪽의 피해량과 발동 조건은 확인하지 않습니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -OutSave showcase_1 -WhatIf
```

`-OutSave`는 시험 세션을 여는 이름입니다. 세이브 파일은 `-Scenes gems`만 만듭니다. 장면 이름은 화면 왼쪽 위와 SKSE 로그의 `showcase n/N`에 나옵니다. `SH_Played`는 모든 장면을 실행했고 시전과 발사, 회전이 실제로 일어났을 때만 통과합니다. 모양과 소리는 눈과 귀로 판단합니다. 준비와 실행 규칙은 [새 게임 시험](#dev10-game)과 같습니다.

시험하는 동안 둘레 5000 안의 액터를 끄고 체력과 매지카를 계속 채웁니다. 지구력은 장면을 시작할 때마다 채웁니다. 들짐승에게 죽으면 엔진이 다른 모드의 저장을 불러와 시험이 끊기기 때문입니다. 다른 모드의 확인 창이 게임을 멈추면 장면도 그만큼 기다리지만, 창은 직접 닫아야 합니다. 회오리바람을 돌던 중이었으면 창이 닫힌 뒤 버튼을 뗐다가 다시 누릅니다. 프렌지 모드의 프렌지가 켜져 있으면 대검을 들었을 때만 양보하는지도 함께 확인하고, 대검의 회오리바람 자세를 보여 주는 동안에는 프렌지의 능력 주문을 뺐다가 되돌립니다. 그 주문이 있으면 프렌지가 대검에 붉은 칼을 겹쳐 씌웁니다.

회오리바람은 바로 앞 90 거리에 적을 세우고 돌며, 한 번도 맞히지 못하면 실패입니다. 머리 추적을 보는 두 장면만 가까운 적 없이 돕니다. 연출 자리 뒤에 멀리 서 있는 표적 둘은 주문과 화살용이고, 회오리바람의 반경 150에 닿지 않습니다.

회오리바람은 가슴에서 머리까지 돌아간 각도의 범위와 0.25초마다의 값을 로그에 적습니다. 한손 검은 앞에 볼 표적을 두고 한 번 더 돌고, 표적이 없을 때와 4도 넘게 다르면 실패입니다. True Directional Movement의 머리 추적이 회전 자세의 목을 꺾지 않는지 보는 장면입니다. 이어서 머리 추적을 막지 않은 회전을 견주어 볼 수 있게 보여 줍니다. 무기마다 카메라를 가장 멀리 빼고 한 번 더 돌아 다리와 발까지 보여 줍니다. 이어서 앞으로 달리면서 돌고, 그동안 몸과 디딘 발이 땅 위를 움직인 거리를 적습니다. 발이 몸만큼 움직였으면 다리가 땅을 딛지 않고 미끄러진 것입니다. 자세를 바꿨으면 이 장면의 녹화로 폼 전체를 봅니다. 화살비와 우박폭풍 탄환은 쏘기 직전에 준비 상태와 비용, 장전한 볼트 수를 적습니다.

회오리바람만 볼 때는 `-Scenes cyclone`을 더합니다. 낮의 3인칭에서 회오리바람 장면만 돌고 끝납니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -Scenes cyclone -OutSave showcase_1 -WhatIf
```

[장비의 고정 옵션 16종](../../docs/검토/2026-12-12-P7-1차-비교.md#gear-rest-10)과 전쟁 깃발, 저격수의 징표, 영혼 공물, 파편 탄환을 볼 때는 `-Scenes gear`를 더합니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -Scenes gear -OutSave showcase_1 -WhatIf
```

장비를 실제로 입고 들어 공격, 포효 키, 은신 키를 누르고, 적이 잃은 생명과 영광, 소환수의 수처럼 일어난 일로 판정합니다. 잰 값은 로그에 `gear:`로 남습니다. 확률 옵션은 고정 옵션의 가장 큰 값으로 두고, 일어날 때까지 되풀이해 쏩니다. 생명을 5000 늘리고 유배자 레벨을 90으로 올리지만 저장하지 않습니다. 근접 범위는 적을 한자리에 세워 두고 플레이어가 10씩 물러나며 잽니다. 공격하거나 쏘는 동안에는 플레이어의 방향을 붙들어 둡니다. AI를 끈 적은 옮겨도 몸이 제때 따라오지 않습니다. 멈춰 선 적이 팔을 뻗은 정도에 따라 닿는 거리가 달라지므로, 같은 적에게 나무 곤봉, 가시 박힌 곤봉, 나무 곤봉의 순서로 휘두릅니다. Precision이 있는지에 따라 재는 길이 다르고, 어느 길로 쟀는지 로그에 적습니다.

패시브 트리의 [작동 표시](../../docs/설계-현황.md)를 게임 화면에서 볼 때는 `-Scenes tree`를 더합니다. 위치와 레인저의 트리, 전직 목록을 펼친 헌트리스의 트리를 8초씩 열고 끝나며, 판정은 녹화한 화면으로 합니다.

젬을 가득 채운 [스킬 화면](../../docs/설계-현황.md)과 보조에 따라 달라지는 전투를 볼 때는 `-Scenes gems`를 더합니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -Scenes gems -OutSave showcase_1 -WhatIf
```

포효 키 조합과 다음 공격 지정을 볼 때는 `-Scenes combo`를 더합니다. 파워 조합, 포효 키 단독, 활과 강공격의 다음 한 번을 차례로 쓰고, 버튼이 게임에 새어 나가거나 다른 칸의 스킬이 나가면 실패로 적습니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -Scenes combo -OutSave showcase_1 -WhatIf
```

회오리바람과 치명타 시 시전을 갖춘 빌드가 게임에서 몇 번 발동하는지 잴 때는 `-Scenes coc`를 더합니다. 유배자 레벨 58, 75, 90의 빌드를 차례로 입고, 죽지 않는 일반 적 넷과 보스 하나, 생명 1,000인 적 넷을 상대로 돕니다. 치명타는 고정하지 않습니다. 매지카는 채워 주되, 보스 장면 하나는 채워 주지 않습니다. 10분쯤 걸립니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only showcase -Scenes coc -OutSave showcase_1 -WhatIf
```

SKSE 로그의 `coc 빌드` 줄은 입은 빌드의 수치를 게임 밖에서 계산한 값과 견줍니다. `coc 결과` 줄에는 회전, 치명타, 쌓인 에너지, 발동 횟수가 나옵니다. 처음 잰 값과 읽는 법은 [치명타 시 시전 측정](../../docs/검토/2026-12-30-치명타-시-시전-측정.md)에 있습니다.

쓸 수 있는 스킬 젬과 보조 젬을 모두 한 번 넘게 씁니다. 같은 스킬을 보조 없이 쓰고 보조를 바꿔 끼워 다시 씁니다. 장면에서 끼우지 않은 스킬 젬이나 보조 젬이 하나라도 있으면 실패하므로, 젬을 새로 만들면 `AutoTestGems.inl`에도 장면을 넣어야 합니다. 이어서 [토템](../../docs/검토/2026-12-29-패시브-첫-묶음.md#use)을 설치해 저절로 쏘기, 내 사격에 맞춰 쏘기, 떨어진 투구와 무기 위에 설치하기, 적의 표적이 되기를 봅니다. 이어서 스킬 화면을 30초쯤 열어 칸을 고르고 보조를 바꿉니다. 끝으로 토템을 둔 채 저장하고 불러와 남은 시간이 이어지는지 봅니다. 이 장면은 `-OutSave` 이름으로 세이브를 하나 남깁니다. 그 이름의 `.ess`나 `.skse`가 이미 있으면 시작하지 않습니다. 저장이 끝나지 않으면 불러오기를 건너뛰고 실패로 적습니다.

카메라는 스킬이 몸에 가리지 않게 왼쪽 뒤에서 봅니다. 각도는 `AutoTestGems.inl`의 `kGemCameraTurn`입니다. 적에게 둘러싸인 장면은 캐릭터 뒤에서 내려다봅니다. 회오리바람을 도는 동안에는 카메라가 캐릭터를 따라 돌기 때문입니다.

스킬마다 계산한 피해, 투사체, 연쇄, 관통 수를 로그에 `showcase 젬`으로 적습니다. 끼울 수 없는 조합, 나가지 않은 시전과 발사, 켜지지 않은 정신력 젬은 실패입니다. 전령은 장면에서 켠 것이 모두 터져야 하고, 천둥의 전령은 떨어진 낙뢰를 셉니다. 영혼 공물은 바치기 전과 바친 동안에 화염구를 한 발씩 쏘아, 맞은 순간 줄어든 생명이 계산 피해와 같은 비율로 늘었는지 봅니다. 토템을 노리는 적은 플레이어와 토템 가운데 하나를 스스로 고르므로, 토템을 때릴 때까지 새 적으로 세 번까지 해 봅니다. 주문과 활 장면은 맞은 적의 수와 줄어든 생명을 적고, 아무도 맞지 않으면 실패로 셉니다. 화살이 닿았는데 엔진이 계산한 피해가 0이면 공격 특전과 방어 특전 가운데 어디서 0이 되는지 함께 적습니다. `EldenSkyrim_RimSkills.esp`가 있으면 적 일부가 무기 공격의 30%를 피하므로, 장면의 표적에서는 그 키워드(`NpcAspectSky`)를 뗍니다.

장면을 짧게 하려고 시험이 대신 만드는 조건이 있습니다. 메타 젬의 에너지는 큰 적중 하나로 채우고, 철의 수호가 모을 피해와 한기의 방어구를 때리는 공격은 시험이 알리며, 전령에 쓰러질 적은 생명을 낮추고 얼리거나 감전시켜 둡니다. 저격수의 징표를 터뜨리는 화살은 치명타로 고정합니다.

MCM Recorder가 있는 모드 목록이면 설정 안내가 끝나도록 200초를 기다린 뒤 시작합니다. 검을 든 채 주문을 장착하면 눌러도 나가지 않으므로(스카이림 원본 주문도 같습니다) 집어넣었다가 다시 꺼낸 뒤 시작합니다. 눌러서 나가지 않은 시전은 주문을 바로 내보내고 그렇게 적습니다. 다른 모드의 알림은 화면 구석에서 가립니다.

회오리바람의 피해 장면은 회전 수, 적중 수, 한 번에 줄어든 생명과 방어력을 빼기 전의 계산값을 로그에 적습니다. 적중 수가 한손은 회전 수와 같고 쌍수는 두 배여야 하며, 줄어든 생명이 계산값을 넘으면 실패입니다. 줄어든 생명은 타격마다 앞뒤를 재서 더합니다. 적은 AI를 끄고 자리에 붙들어 둡니다. 한 장면은 적의 중심을 반경 밖에 두고 몸만 닿게 세웁니다. 다른 한 장면은 적이 움직이고 막게 두므로 맞았는지만 봅니다. 시작할 때의 이동을 붙들지 않고 도는 장면도 있습니다. 견주려고 기록만 하고 판정하지 않습니다. 재는 동안 치명타를 끄고 플레이어를 무적으로 둡니다. 무적이 아니면 적의 센 한 방에 Acheron이 플레이어를 쓰러뜨리고 싸움을 멈춥니다.

지구력을 0으로 붙들어 두고 누르는 장면이 둘 있습니다. 매지카가 있으면 바로 돌아야 하고, 매지카도 없으면 한 번도 돌지 않아야 합니다.

버튼을 누르고 있는 동안 비틀거리게 하거나 넘어뜨리거나 무기를 바꾸는 장면이 여덟 있습니다. [비틀거림이 끝나는 대로 다시 도는 규칙](../../docs/검토/2026-12-12-P7-1차-비교.md#cyclone-stagger)을 끈 장면은 1초 넘게 늦어야 하고, 켠 장면 다섯은 몸을 가누고 무기를 다 뽑은 때와 0.1초 안에 맞춰 돌아야 합니다. 그 가운데 둘은 무기를 바꿉니다. 비틀거리는 동안 버튼을 뗀 장면은 돌지 않아야 합니다. 약한 경직을 거는 장면은 회전이 끊기지 않아야 합니다.

짧게 누른 일반 공격은 [시작할 때의 이동을 붙드는 처리](../../docs/검토/2026-12-12-P7-1차-비교.md#cyclone-reach)가 있을 때와 없을 때 같은 거리를 나아가야 합니다. 쓰러진 동안의 장면은 Acheron이 붙이는 키워드를 플레이어에게 붙이고, 누르고 있어도 한 번도 돌지 않는지 봅니다.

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
python -B -I tools/compiler/preview_gems_poe2.py --old-pob $pob05 --pob $pob10 --game $game10
if ($LASTEXITCODE) { throw '젬 비교 실패' }
python -B -I tools/compiler/preview_items_poe2.py --old-pob $pob05 --pob $pob10 --old-game $game05 --game $game10
if ($LASTEXITCODE) { throw '장비 비교 실패' }
```

출력은 `data/poe2/raw/` 아래 `gems-1.0-preview-pob-0.25.0/review.json`과 `items-1.0-preview-pob-0.25.0/review.json`입니다. 같은 명령 끝에 `--check`를 붙이면 파일을 쓰지 않고 기존 결과와 바이트 단위로 대조합니다. 두 보고서의 `playable`은 항상 거짓입니다. 기존 팩과 ID 기준선은 유지합니다.

<a id="p3-preview"></a>

### P3 트리 1.0 형식 검증

`preview_tree_poe2.py`는 PoB 0.25.0의 `TreeData/1_0/tree.lua`와 1.0.0 게임 표를 대조합니다. 기존 `skyrimpoe_tests.exe`가 필요합니다. 빌드 폴더가 다르면 `$tests`를 조정합니다. `--pob`과 `--game`으로 원본 위치를 지정할 수 있습니다.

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

[P7 회귀 시험](../compiler/test_preview_inputs.py)은 위 비교본과 0.5 원천, 게임 표 두 판에서 전투 근거·젬 연결·장비 및 어픽스 변화를 확인합니다. [전직 정답](../../data/poe2/answers/p3-choices-1.0.json)은 1.0.0 게임 표로만 만듭니다. `choice_answers.py`는 기본적으로 대조만 하며 `--print`로 새 후보를 확인할 수 있습니다. 정답을 비교본에서 자동 갱신하지 않습니다. `skyrimpoe_tests.exe --check-choice-tree <source.json>`도 이 정답을 직접 읽습니다.

1.0 결과는 `data/poe2/raw/tree-1.0-preview-pob-0.25.0/`에만 씁니다. 처음에는 `extract_tree_game10.py`를 `--check` 없이 실행해 별도 폴더에 추가 표를 준비합니다. 이후 `--check`로 원본을 대조합니다. `review.json`의 `review.choiceEffects`와 `review.choicePrerequisites`에서 선택과 조건을 확인할 수 있습니다. `parsed.json`은 본 노드와 선택별 문구를 구별합니다. 문구 파싱, 경로 허용, 스킬 실행은 따로 확인합니다. [최초 형식 검증](../../docs/검토/2026-12-12-P3-트리-호환.md)과 [전직 구현·검증](../../docs/검토/2026-12-12-P3-전직-구현.md)에 지원 범위를 적었습니다.

`review.json`의 `chargeWindows`는 충전 소모 8초의 게임 표와 C++ 파서 대조에 사용한 기대값입니다. `support.fromPlayable.lostFull`에는 0.5에서 완전 지원이던 공통 ID 중 1.0에서 일부만 적용되거나 보류된 노드와 영향을 받는 변형이 기록됩니다.

[전투 패시브 8종](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-combat), [치명타 피해 보너스 4조건](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-critical), [관통 횟수별 명중 피해](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-pierce), [양손 효과 범위](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-two-hand-area), [최초 타격 피해](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-opening-blow), [최초 타격 치명타와 전투 조건](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-combat-windows)은 `test_tree_preview.py`에서 게임 표의 스탯 ID와 값을 C++ 결과에 대조합니다. 게임 표와 툴팁의 줄 순서가 달라도 같은 효과를 찾습니다. `--check-choice-tree`는 세 시작 경로 외에 전투 패시브 32개 경로의 할당·저장 왕복·회수도 확인합니다. 브라우저 시험은 대표 경로의 툴팁, [#2511 작렬](../../docs/PoE2-1.0-통합-구현-설계서.md#preview-sundering)의 두 줄, #27999·#45777과 #11410·#61487, #28371·#60560·#29527의 한국어 설명, #1466·#61601의 일부 적용 표시를 확인합니다. #7344는 쉐도우와 몽크의 서로 다른 효과를 비교합니다. #5284는 PoB에 없는 최대 50%를 게임 표에서 대조하고 `pinnedBonus`에 게임 문구와 자체 번역 출처를 남깁니다. #41210은 듀얼리스트의 ‘완전 무장’과 머서너리의 ‘튕겨 쏘기’를 각각 확인합니다.

`review.json`의 최상위 `support`에서 일반 경로 전체(`ordinaryPath`), 결정 213의 전투 스탯에 한정한 결과(`decision213OrdinaryPath`), 키스톤과 선택 효과를 각각 확인합니다. `choiceGrants`는 부여 출처, 서로 다른 스킬, 실행 경로를 지원하는 스킬을 따로 셉니다. 직접 부여 스킬은 `directGrants`에 있습니다. 집계는 컴파일된 지원 표시를 기준으로 하며 게임 재현 여부는 구현 기록에 따로 남깁니다.

`prepare_choice_trial.py`는 전용 게임 시험에만 사용합니다. 같은 빌드의 0.5 패키지와 C++ 시험 프로그램을 주고 별도 출력 폴더를 지정합니다. 일반 패키지와 라이브 모드 폴더에 비교본을 덮어쓰지 않습니다. `rebuild_tree_poe2.py`는 `--check`가 없으면 기존 0.5 정식 파일을 갱신합니다.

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

위의 `$tests`와 같은 실행 파일을 사용합니다. 0.5 원본·클라이언트 0.5.5h 및 1.0.0 추출본, 검증한 트리 비교 입력이 필요합니다. 장비 비교는 1.0 추출 매니페스트가 가리키는 로컬 GGPK와 추출 폴더 상위의 `dl/LibGGPK3-v2.7.5-win-x64.zip`, `native/oo2core.dll`, PowerShell 7을 사용합니다. 도구와 무기·방패 표의 해시를 검사하고 원본은 읽기만 합니다. 첫 두 명령은 외부 빌드 폴더에 `trial-gems.json`과 `trial-items.json`을 씁니다. 기존 트리 비교본이 없다면 먼저 `preview_tree_poe2.py --tests $tests`로 생성합니다.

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

[화살비](../../docs/검토/2026-12-12-P7-1차-비교.md#rain-10)와 [우박폭풍 탄환](../../docs/검토/2026-12-12-P7-1차-비교.md#hail-10)은 1.0 전용입니다. 기존 54개 젬 폼을 유지하고 개발판 ESP 사본에만 MISC 0x948과 0x949를 추가합니다. 원본 ESP와 장부는 수정하지 않습니다. 기존 후보를 재사용할 때는 두 젬을 포함한 젬 56개와 석궁 26종의 장전 시간을 담아 다시 생성하세요.

`plugin/build.bat gen1`과 [오프라인 통합 시험](#offline-bundle)을 마친 뒤 같은 빌드의 실행 파일을 사용합니다. 모션용 `$stockData`는 로컬 Skyrim Data 폴더, `$motionGen`과 `$hkxc`는 [모션 제작 환경](../../prototypes/03-cyclone-clip/README.md)의 도구 폴더와 변환기 실행 파일입니다. 개발판은 자체 제작한 3인칭 발사 HKX 6개의 SHA-256을 대조합니다. 모션 원천이 바뀌면 발사·장전 이벤트, 뼈와 자세를 다시 검수한 뒤 개발판 해시를 갱신합니다. 다음 명령은 게임이나 MO2를 실행하지 않습니다.

```powershell
# 최초 생성 시 로컬 도구 경로를 지정한다. 기본 생성 폴더와 원본 파일은 배치하지 않는다.
python -B prototypes/03-cyclone-clip/gen_rain_release.py --archive "$stockData/Skyrim - Animations.bsa" --motion-gen "$motionGen" --hkxc "$hkxc" --out "G:/skyrim-build/SkyrimPoE/build/rain-motion"
python -B tools/vfx/build_vfx_nifs.py --check
python -B tools/package/dev10.py --tests $tests
python -B tools/package/dev10.py --tests $tests --check
```

출력은 외부 빌드 폴더의 `package-1.0-dev-<빌드 ID>`입니다. 같은 경로가 있으면 덮어쓰지 않고 전체 파일과 재생성된 목록을 대조합니다. 출력된 경로를 `POE_DEV_PACKAGE` 환경 변수로 지정하고 `python -B -m pytest tools/package/test_dev10.py`를 실행하면 패키지에 들어간 트리, 세 직업의 시작 경로와 파일 교체 거부를 확인합니다. 일반 배치나 공개용 검사는 개발판을 거부합니다. 기존 캐릭터에는 사용하지 않습니다. Armoured Vest와 Tribal Bow 외에 [방어구·철퇴·활·석궁 14종](../../docs/검토/2026-12-12-P7-1차-비교.md#fixed-gear)도 고정 효과를 교체하면서 저장하는 값의 개수가 달라졌습니다. 후속 전환에서도 [강화 강타 철퇴 세 종류와 모닝스타](../../docs/검토/2026-12-12-P7-1차-비교.md#gear-effects-10), [챔피언 흉갑](../../docs/검토/2026-12-12-P7-1차-비교.md#gear-blackfire-10)에 굴림값이 하나씩 추가됐습니다. 검은불 석궁은 추가 굴림값이 없습니다. 같은 판의 다른 빌드는 자동 차단되지 않으므로 [개발판별 새 시험 저장](../../docs/검토/2026-12-12-P7-1차-비교.md#channel-rate)을 사용합니다.

<a id="dev10-game"></a>
### 1.0 개발판 새 게임 시험

[결정 501의 첫 시험](../../docs/검토/2026-12-12-P7-1차-비교.md#dev10-game)은 캐릭터 생성과 활 조작을 사람이 직접 합니다. 아래 명령은 준비할 내용만 보여 줍니다. 표지를 쓰거나 게임을 시작하지 않습니다.

```powershell
.\tools\autotest.ps1 -Action arm -Only dev10 -OutSave dev10_2026121801 -WhatIf
```

1. 실제 배치·실행 승인 후 공용 잠금을 잡고 게임이 꺼진 상태에서 분리된 시험 프로필과 저장 위치를 확인합니다. 위에서 검증한 개발판 한 벌만 사용합니다. 일반 배치 명령은 개발판을 거부합니다. `GiveStarterGems=true`를 유지합니다.
2. `-Action status`로 다른 시험의 표지를 확인합니다. `dev10_` 뒤에 숫자 1~12자리를 붙여 **매번 새 이름**을 씁니다. `.ess`와 `.skse`가 모두 없어야 합니다. 입력 저장은 받지 않습니다. 실행 직전에만 위 명령에서 `-WhatIf`를 빼고 준비한 뒤 MO2에서 SKSE를 실행합니다. 기본 제한은 캐릭터 생성을 포함해 1,800초입니다. 긴 도입부가 있다면 준비할 때 `-TimeoutSec 3600`처럼 늘릴 수 있습니다(최대 7,200초).
3. 메인 메뉴의 새 게임 진입은 자동입니다. 캐릭터 생성을 마치고 시작 방에서 나온 뒤 활과 화살을 장비합니다. 유배자 1레벨에 스킬 패널(기본 K)에서 **다중 사격** 또는 **관통**을 **가방에 받기**로 받고 활 발사에 연결합니다. 연결은 시작 젬 화면에서 진행합니다.
4. 전투로 유배자 2레벨이 되면 남은 한 개를 받아 같은 칸에 연결합니다. **각 레벨에 연결까지 마치기 전에 다음 레벨로 넘어가면 시험이 실패합니다.** 패널을 닫고 적을 향해 활을 끝까지 당겨 쏩니다. 발사 확인 안내가 나올 때까지 한 발씩 시도합니다. 전투와 메뉴가 끝나면 시험이 한 번 저장하고 같은 슬롯을 불러온 뒤 패널을 검사하고 게임을 종료합니다. 수동 저장·불러오기와 다른 새 게임 진입은 피합니다.
5. `.\tools\autotest.ps1 -Action report`로 **이번 실행의 빌드 ID와 슬롯**을 먼저 확인합니다. `D10_0`부터 `D10_7`까지 통과하고 종료 직전 보호 검증을 거쳐 `PASS=8/8 FAIL=0 WARN=0 RESULT=PASS`가 있어야 성공입니다. 빌드가 다르거나 표지를 소비하지 못하면 시험을 시작하지 않으므로 이전 보고서를 채택하지 않습니다. 시험 저장 쌍은 남깁니다. 시험 환경을 복원한 뒤 잠금을 해제합니다.

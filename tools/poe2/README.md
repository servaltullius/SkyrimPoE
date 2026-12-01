# PoE2 원천 팩

저장소 루트에서 Python 3.11 이상으로 실행합니다. 추출기는 PoB 배포 파일을 읽고 Lua 함수와 수식은 실행하지 않은 채 기록합니다.

```powershell
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_5 --out data/poe2/raw/0.5 --ko "<ko-KR 폴더>" --summary data/poe2/0.5.summary.json
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_4 --game-version 0.4 --only tree --out data/poe2/raw/tree-0.4
python -I tools/poe2/extract.py --pob "<PoB 폴더>" --tree-version 0_5 --only tree --out data/poe2/raw/tree-0.5
python -I tools/poe2/diffraw.py --old data/poe2/raw/tree-0.4 --new data/poe2/raw/tree-0.5 --out data/poe2/raw/tree-diff.json --md data/poe2/raw/tree-diff.md
python -m pytest tools/poe2 -q
```

- `--ko`, `--summary`, `--md`는 선택 사항입니다. `--game-version`의 기본값은 `0.5`입니다. `--only tree`는 `meta.json`과 `tree.json`을 만듭니다. `--allow-out-anywhere`로 시험용 임시 폴더에 쓸 수 있습니다.
- `meta.json`은 판과 스키마를 기록합니다. `sourceSha256`은 읽은 파일과 계산 모듈 다섯 개의 SHA-256, `pobManifestSha1`은 매니페스트에 있는 SHA-1입니다. 경로는 PoB 기준입니다. Windows에서 번역 폴더가 다른 드라이브에 있으면 `ko/파일명`으로 기록합니다.
- Lua 표는 `$table`의 `array`와 `fields`에 배열 원소와 키-값 쌍을 각각 선언 순서대로 담습니다. 실수 원문은 `$number`, 호출과 이름 참조는 `$call`과 `$name`, 함수는 `$function`과 시작 줄에 담습니다. `$binary`는 산술식의 연산자와 피연산자를 보존합니다.
- `gems.json`, `bases.json`, `misc.json`은 파일·키·값을 가진 항목 배열입니다. `duplicateOf`는 앞선 같은 젬 선언의 1부터 시작하는 순번입니다. 베이스의 `overrides`는 PoB 로드 순서에서 앞선 키를 덮는 경우입니다. 일반 유효 키는 로드와 덮어쓰기 처리 뒤 `runeforged`와 `hidden`을 제외해 셉니다.
- `skills.json`에는 스킬 대입 `entries`와 리소스 표 `fileReturns`가 있습니다. `tree.json`, `essences.json`, `questRewards.json`은 반환 표 전체, `mods.json`은 Mod 파일별 반환 표입니다. `uniques.json`은 긴 괄호의 원문 블록과 파일·순번·표시명·베이스를 기록합니다.
- `ko.json`은 파일별 두 열 번역과 `parseWarnings`를 담습니다. 엄격 모드 오류가 난 두 열은 기본 CSV 모드의 결과를 쓰고, 두 열이 아닌 레코드는 파일과 물리 줄 번호를 기록합니다.

## 판 비교와 1.0 반영

1.0용 PoB에서 새 원천 팩을 추출한 뒤 세대 1 팩과 기준선을 넣어 비교합니다.

```powershell
python -I tools/poe2/diffraw.py --old data/poe2/raw/0.5 --new data/poe2/raw/1.0 --packs data/packs/gen1 --packs data/packs/rules.json --selection data/poe2/gem-effects.json --baseline data/poe2/id-baseline/gen1.json --out data/poe2/raw/0.5-to-1.0.json --md data/poe2/raw/0.5-to-1.0.md
```

`--packs`에는 폴더(바로 아래의 `*.json`)나 JSON 파일을 지정합니다. 여러 번 지정할 수 있고 같은 파일은 한 번만 읽습니다. `--selection`과 `--baseline`은 각각 선택 사항이며 `--packs`와 함께 사용합니다. `--md`는 JSON 보고서의 한국어 요약을 별도 파일로 씁니다.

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

남아 있는 키는 해당 근거를 옛 팩에서 혼자 가질 때 분할 원천으로, 새 팩에서 혼자 가질 때 병합 목적지로 묶을 수 있습니다. 중복 키의 앞선 선언은 `kinds`에서 확인할 수 있고, 후보와 재검토 집계에는 마지막 선언을 반영합니다. `adopted.uncoveredInputs`에는 원천 해시가 없는 PoB `StatDescriptions`나 게임 표(`data/balance/*`, `ggpk/*` 등)가 나타납니다. 젬 스탯 설명의 변경은 젬 컴파일러를 다시 돌릴 때 ID 기준선의 의미 지문이 검출합니다. 한국어 표시명(`ggpk/ko`)은 별도로 비교합니다.

후보와 `migrationInput`을 검토해 대응을 확정하고 `data/migrations/README.md` 형식으로 대응표를 작성할 수 있습니다. 대응표 작성과 적용, 환불은 별도 절차입니다.

`data/poe2/raw/`의 원천 팩과 비교 보고서는 로컬에 둡니다. 공개 저장소에는 도구와 판·개수·해시만 담은 `*.summary.json`을 넣습니다. PoB 데이터의 권리는 Grinding Gear Games와 해당 배포본의 권리자에게 있습니다.

# PoE2 이펙트·사운드 전체 참조 카탈로그 (2026-12-22)

오리지널 SkyrimPoE 이펙트 및 사운드 연구 전용. 게임 원본이나 참조 리소스를 모드 배포물에 포함하지 않는다. 원본 에셋 및 전체 카탈로그는 공개 저장소 밖에 둔다.

- 로컬 참조 루트: `G:\skyrim-build\poe2-asset-lab\reference-20261222\`
- `README.md`: 자료 구성 및 검색 예시
- `catalog.sqlite`, `reference-index.csv`: 셰이더 캐시 제외 1,157,816개 이름이 확인된 경로. `all-paths.txt.gz`: 캐시 포함 5,027,170개.
- `raw/`: 대상 492,865개 중 492,864개 실제 추출, 총 9,627,848,128 bytes. 사운드 68,973개 전부, PET 42,464개, TRL 6,500개, EPK 9,901개, ATL 1,005개, FXGRAPH 13,149개, MAT 251,630개 등. 빈 파일·초과 파일 0. 누락은 `art/uiart/scrolling_hotmetal.mat` 한 개(FileNotFound 재현).
- `verification.json`, `missing-raw.txt`, `verify_extract.py`: 전수 대조, 누락 목록과 재검증 도구.
- 출처: 로컬 한국 클라이언트 `F:\Kakaogames\Path of Exile2\Content.ggpk`, 크기 367,232,271,869 bytes. 추출 전후 크기 및 수정 시각 일치. 온라인 최신 패치라고 단정하지 않는다.

## 연구 사용법
`SELECT path, category, raw_requested FROM assets WHERE path LIKE '%fireball%';` 등으로 경로를 검색한다. 애니메이션 타임라인과 이펙트/오디오의 연결은 대상 파일을 직접 대조한다. 모델·텍스처·애니메이션 자체는 카탈로그에 포함되나 현재 전체 원본 추출 대상은 아니다. 이펙트 원본의 색·형태·타이밍은 독립적인 구현의 참고 자료로만 사용하며 스카이림에 맞춰 자체 제작하고 검증한다.

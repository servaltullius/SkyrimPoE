# Magelight UI API 헤더

`MagelightUI_API.h`는 [Severause/MagelightUI](https://github.com/Severause/MagelightUI)의 `api/MagelightUI_API.h`를 그대로 옮긴 것입니다(MIT, 같은 폴더의 `LICENSE`).

- 옮긴 커밋: `7f18fb6cf8e71c40a96d4285da625d41c3814d00` (2026-12-01, 기능 이력의 마지막 판 1.10.0)
- 쓰는 곳: `plugin/src/runtime/UiHost.cpp`만 이 헤더를 포함합니다(`<windows.h>`를 끌어오므로 다른 파일에 퍼뜨리지 않음).
- 요구하는 호스트: Magelight UI 1.10.0 이상(`UiHost.cpp`의 `kMinHost*`). 헤더를 새 판으로 바꾸면 그 판 이후에 생긴 함수를 부르지 않는지 `CHANGELOG.md`의 "API feature history"로 확인합니다.

수정하지 않습니다.

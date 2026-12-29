# SKSE Menu Framework API 헤더

`SKSEMenuFramework.h`는 [QTR-Modding/SKSE-Menu-Framework-3-API](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API)의 같은 파일을 그대로 옮긴 것입니다(LGPL-2.1, 같은 폴더의 `LICENSE`).

- 옮긴 커밋: `1dcb70179076aae4ab626f43c5baab2735ca5877`
- 쓰는 곳: `plugin/src/runtime/SettingsMenu.cpp`만 이 헤더를 포함합니다(`<windows.h>`를 끌어오므로 다른 파일에 퍼뜨리지 않음).
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) 본체는 배포하지 않습니다. 설치하지 않아도 모드는 작동하고, 그때는 `SkyrimPoE.ini`로 설정합니다.
- 이 헤더의 함수는 실행할 때 DLL에서 찾습니다. ImGui 함수는 없으면 확인하지 않고 부르므로, 쓰는 함수가 3.8.0판 DLL에 있는지 확인한 뒤 더합니다.

수정하지 않습니다.

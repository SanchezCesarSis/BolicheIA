#include "aplicacion/aplicacion.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <string>
#endif

int main() {
#ifdef _WIN32
    // Version desplegada (carpeta con el .exe): se trabaja desde la carpeta
    // del ejecutable para encontrar bolos.onnx, logo.png y las DLL aunque se
    // abra con doble clic o desde un acceso directo.
    wchar_t ruta[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, ruta, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring carpeta(ruta, n);
        const size_t barra = carpeta.find_last_of(L"\\/");
        if (barra != std::wstring::npos) {
            carpeta.resize(barra);
            SetCurrentDirectoryW(carpeta.c_str());
        }
    }
#endif
    procesarVideo();
    return 0;
}

#include "aplicacion/aplicacion.h"

#include "configuracion.h"
#include "interfaz/aviso_pista.h"
#include "interfaz/clave_atajos.h"
#include "interfaz/interfaz.h"
#include "interfaz/pista.h"
#include "interfaz/tablero.h"
#include "marcador.h"
#include "vision/detector_barra.h"
#include "vision/detector_yolo.h"
#include "vision/preprocesado.h"
#include "vision/seguimiento_tiros.h"
#include "vision/validador_pinos.h"
#include "vision/verificador_acomodo.h"
#include "vision/mapa_pinos.h"
#include "vision/franjas_pinos.h"

#include <opencv2/opencv.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <Windows.h>
#include <dshow.h>
#include <oleauto.h>
#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

namespace {

constexpr int CAMARA_ANCHO = 1280;
constexpr int CAMARA_ALTO = 720;
// 30 FPS en MJPG: con DirectShow muchas webcams sin comprimir (YUY2) bajan a
// 10-15 FPS en 1280x720. Mas cuadros = mas oportunidades de ver la bola (se
// confirma con 2 cuadros) y la barra. Los tiempos del seguimiento van en ms.
constexpr int CAMARA_FPS = 30;

int64_t ahoraMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

#ifdef _WIN32
std::string aUtf8(const wchar_t* texto) {
    if (texto == nullptr) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, texto, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string salida(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, texto, -1, salida.data(), n, nullptr, nullptr);
    return salida;
}

// Nombres de las camaras en el mismo orden en que OpenCV las numera: el
// indice de esta lista es el que espera VideoCapture.
std::vector<std::string> nombresCamaras() {
    std::vector<std::string> nombres;
    ICreateDevEnum* enumerador = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&enumerador)))) {
        return nombres;
    }
    IEnumMoniker* monikers = nullptr;
    if (enumerador->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &monikers, 0) == S_OK &&
        monikers != nullptr) {
        IMoniker* moniker = nullptr;
        while (monikers->Next(1, &moniker, nullptr) == S_OK) {
            IPropertyBag* datos = nullptr;
            if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&datos)))) {
                VARIANT valor;
                VariantInit(&valor);
                if (SUCCEEDED(datos->Read(L"FriendlyName", &valor, nullptr)) &&
                    valor.vt == VT_BSTR) {
                    nombres.push_back(aUtf8(valor.bstrVal));
                }
                VariantClear(&valor);
                datos->Release();
            }
            moniker->Release();
        }
        monikers->Release();
    }
    enumerador->Release();
    return nombres;
}
#endif

// Las camaras virtuales (OBS, Snap, ManyCam...) muestran un logo en vez de la
// pista. Se prueban al final, solo si no hay ninguna camara fisica.
bool esCamaraVirtual(const std::string& nombre) {
    std::string n = nombre;
    std::transform(n.begin(), n.end(), n.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return n.find("obs") != std::string::npos || n.find("virtual") != std::string::npos ||
           n.find("snap camera") != std::string::npos ||
           n.find("manycam") != std::string::npos ||
           n.find("xsplit") != std::string::npos;
}

// La camara integrada del portatil suele aparecer antes que la webcam USB.
// Se puntua el nombre para elegir la externa por defecto: negativo = parece
// integrada, positivo = parece USB/externa. No es una regla fija: si no hay
// ninguna clara, se mantiene el orden de Windows.
bool nombreContiene(const std::string& nombre, const char* texto) {
    return nombre.find(texto) != std::string::npos;
}

int puntuacionCamaraExterna(const std::string& nombre) {
    std::string n = nombre;
    std::transform(n.begin(), n.end(), n.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });

    int puntaje = 0;
    static const char* internas[] = {
        "integrated", "integrada", "internal", "interna", "front camera",
        "front webcam", "frontal", "ir camera", "infrared", "hd uvc webcam",
        "built-in", "built in", "easycamera", "truevision"
    };
    for (const char* texto : internas)
        if (nombreContiene(n, texto)) puntaje -= 100;

    static const char* externas[] = {
        "usb 2.0 camera", "usb2.0 camera", "usb camera", "usb webcam",
        "usb video", "external", "externa", "webcam usb"
    };
    for (const char* texto : externas)
        if (nombreContiene(n, texto)) puntaje += 50;
    return puntaje;
}

// Preferencia recordada por nombre (no por indice): Windows puede cambiar el
// orden al conectar/desconectar dispositivos. Se guarda en LocalAppData, una
// por pista (camara_preferida.txt / pista2_camara_preferida.txt).
std::filesystem::path rutaPreferenciaCamaraDe(int n) {
    const char* local = std::getenv("LOCALAPPDATA");
    const std::filesystem::path carpeta =
        (local != nullptr && *local != '\0')
            ? std::filesystem::path(local) / "BolicheIA"
            : std::filesystem::current_path();
    return carpeta / pista::archivoDe("camara_preferida.txt", n);
}

std::string leerLinea(const std::filesystem::path& ruta) {
    std::ifstream archivo(ruta);
    std::string linea;
    if (!std::getline(archivo, linea)) return {};
    while (!linea.empty() &&
           (linea.back() == '\r' || linea.back() == '\n' || linea.back() == ' '))
        linea.pop_back();
    return linea;
}

std::string leerCamaraPreferidaDe(int n) { return leerLinea(rutaPreferenciaCamaraDe(n)); }

void guardarCamaraPreferida(const std::string& nombre) {
    std::error_code ec;
    const auto ruta = rutaPreferenciaCamaraDe(pista::numero());
    std::filesystem::create_directories(ruta.parent_path(), ec);
    std::ofstream archivo(ruta, std::ios::trunc);
    if (archivo) archivo << nombre << "\n";
}

std::string minusculas(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

// Indice (entre los dados) de la camara con ese nombre, o -1. Primero igual,
// luego por si el nombre cambio de mayusculas o sufijo.
int buscarCamaraPorNombre(const std::vector<std::string>& nombres,
                          const std::vector<int>& candidatas, const std::string& nombre) {
    if (nombre.empty()) return -1;
    const std::string buscada = minusculas(nombre);
    for (int i : candidatas)
        if (minusculas(nombres[i]) == buscada) return i;
    for (int i : candidatas) {
        const std::string n = minusculas(nombres[i]);
        if (n.find(buscada) != std::string::npos || buscada.find(n) != std::string::npos)
            return i;
    }
    return -1;
}

// Camara que tiene abierta cada pista (para el menu de la tecla V y para que
// la Pista 2 no elija por defecto la camara de la Pista 1).
const char* ARCHIVO_CAMARA_EN_USO = "camara_en_uso.txt";
std::string camaraEnUsoDe(int n) { return leerLinea(pista::archivoDe(ARCHIVO_CAMARA_EN_USO, n)); }

// Camara elegida con la tecla V en esta ejecucion (indice); -1 = ninguna.
int camaraElegidaV = -1;
// Camara abierta ahora (indice y nombre).
int camaraAbiertaIndice = -1;

std::vector<std::string>& listaNombresCamaras() {
    static std::vector<std::string> nombres;
    return nombres;
}

// Orden de camaras a probar para ESTA pista: la elegida con V, la forzada con
// BOLICHEIA_CAMARA (Pista 2: BOLICHEIA_CAMARA2), la preferida guardada de la
// pista, y si no hay, la fisica con pinta de USB/externa (con 2 pistas, la
// Pista 2 toma la siguiente que no sea la de la Pista 1); luego las demas
// fisicas y por ultimo las virtuales. recalcular = volver a enumerar.
const std::vector<int>& ordenCamaras(bool recalcular = false) {
    static std::vector<int> orden;
    static bool calculado = false;
    if (calculado && !recalcular) return orden;
    calculado = true;

    std::vector<int> fisicas, virtuales, todas;
    std::vector<std::string>& nombres = listaNombresCamaras();
    nombres.clear();
#ifdef _WIN32
    nombres = nombresCamaras();
    for (int i = 0; i < (int)nombres.size(); ++i) {
        todas.push_back(i);
        const bool virtual_ = esCamaraVirtual(nombres[i]);
        (virtual_ ? virtuales : fisicas).push_back(i);
        std::cout << "Camara " << i << ": " << nombres[i]
                  << (virtual_ ? " (virtual, se prueba al final)" : "") << std::endl;
    }
#endif
    std::vector<int> resultado;
    auto agregar = [&resultado](const std::vector<int>& lista) {
        for (int i : lista)
            if (std::find(resultado.begin(), resultado.end(), i) == resultado.end())
                resultado.push_back(i);
    };

    // Elegida con V: solo esa. Si no abre, la pista espera (no toma la
    // camara de la otra pista).
    if (camaraElegidaV >= 0) {
        orden = {camaraElegidaV};
        return orden;
    }

    const char* forzada =
        std::getenv(pista::numero() == 1 ? "BOLICHEIA_CAMARA" : "BOLICHEIA_CAMARA2");
    bool prioridadFijada = false;
    if (forzada != nullptr) {
        try {
            resultado.push_back(std::stoi(forzada));
            std::cout << "Camara forzada por variable de entorno: " << forzada << std::endl;
            prioridadFijada = true;
        } catch (const std::exception&) {
            std::cout << "Indice de camara no valido: " << forzada << std::endl;
        }
    }

    if (!prioridadFijada && !fisicas.empty()) {
        // 1) La camara elegida antes en esta pista.
        int elegida = buscarCamaraPorNombre(nombres, fisicas,
                                            leerCamaraPreferidaDe(pista::numero()));

        // 2) Sin preferencia: la fisica con pinta de USB/externa. Con 2
        //    pistas se saltan las de la otra pista (la que tiene abierta o la
        //    que tiene guardada).
        if (elegida < 0) {
            std::vector<int> libres = fisicas;
            if (pista::varias()) {
                for (const std::string& otra : {camaraEnUsoDe(pista::otra()),
                                                leerCamaraPreferidaDe(pista::otra())}) {
                    const int usada = buscarCamaraPorNombre(nombres, libres, otra);
                    if (usada >= 0 && libres.size() > 1)
                        libres.erase(std::find(libres.begin(), libres.end(), usada));
                }
            }
            std::vector<int> ranking = libres;
            std::stable_sort(ranking.begin(), ranking.end(), [&](int a, int b) {
                const int pa = puntuacionCamaraExterna(nombres[a]);
                const int pb = puntuacionCamaraExterna(nombres[b]);
                return pa != pb ? pa > pb : a > b;
            });
            // Sin la de la otra pista a la vista (aun no abre): la Pista 2
            // toma la segunda del ranking.
            int pos = 0;
            if (pista::varias() && libres.size() == fisicas.size())
                pos = std::min<int>(pista::numero() - 1, (int)ranking.size() - 1);
            elegida = ranking[pos];
            if (puntuacionCamaraExterna(nombres[elegida]) > 0)
                guardarCamaraPreferida(nombres[elegida]);
        }

        if (elegida >= 0) {
            resultado.push_back(elegida);
            std::cout << "Camara preferida: " << nombres[elegida] << " (indice " << elegida
                      << ")" << std::endl;
        }
    }

    agregar(fisicas);
    agregar(virtuales);
    if (todas.empty()) {          // sin enumeracion: indices habituales
        for (int i = 0; i < 4; ++i) resultado.push_back(i);
    }
    orden = resultado;
    return orden;
}

// Ajustes opcionales de camara por variables de entorno. Sirven para
// compensar la luz azul sin recompilar; el rango de cada propiedad depende
// del driver, asi que se imprime el valor que la camara acepta de verdad.
void aplicarAjustesCamara(cv::VideoCapture& cam) {
    auto leer = [](const char* nombre, double& valor) {
        const char* texto = std::getenv(nombre);
        if (!texto || !*texto) return false;
        char* fin = nullptr;
        const double v = std::strtod(texto, &fin);
        if (fin == texto) return false;
        valor = v;
        return true;
    };
    auto aplicar = [&cam](const char* nombre, int propiedad, double valor) {
        try {
            if (!cam.set(propiedad, valor))
                std::cout << "Camara: " << nombre << " no aceptado por el driver"
                          << std::endl;
        } catch (const cv::Exception& e) {
            std::cout << "Camara: " << nombre << " fallo: " << e.what() << std::endl;
        }
    };

    std::cout << "Camara valores actuales: brillo=" << cam.get(cv::CAP_PROP_BRIGHTNESS)
              << " contraste=" << cam.get(cv::CAP_PROP_CONTRAST)
              << " saturacion=" << cam.get(cv::CAP_PROP_SATURATION)
              << " gamma=" << cam.get(cv::CAP_PROP_GAMMA)
              << " ganancia=" << cam.get(cv::CAP_PROP_GAIN)
              << " exposicion=" << cam.get(cv::CAP_PROP_EXPOSURE)
              << " autoexposicion=" << cam.get(cv::CAP_PROP_AUTO_EXPOSURE) << std::endl;

    double valor = 0.0;
    if (leer("BOLICHEIA_BRILLO", valor)) aplicar("brillo", cv::CAP_PROP_BRIGHTNESS, valor);
    if (leer("BOLICHEIA_CONTRASTE", valor)) aplicar("contraste", cv::CAP_PROP_CONTRAST, valor);
    if (leer("BOLICHEIA_SATURACION", valor))
        aplicar("saturacion", cv::CAP_PROP_SATURATION, valor);
    if (leer("BOLICHEIA_GAMMA", valor)) aplicar("gamma", cv::CAP_PROP_GAMMA, valor);
    if (leer("BOLICHEIA_GANANCIA", valor)) aplicar("ganancia", cv::CAP_PROP_GAIN, valor);

    // DirectShow: 0.25 = manual, 0.75 = automatico.
    double autoExposicion = -1.0;
    const bool tieneAuto = leer("BOLICHEIA_AUTO_EXPOSICION", autoExposicion);
    if (tieneAuto)
        aplicar("autoexposicion", cv::CAP_PROP_AUTO_EXPOSURE,
                autoExposicion != 0.0 ? 0.75 : 0.25);

    // Si se fija la exposicion y no se pidio auto, se pasa a manual.
    if (leer("BOLICHEIA_EXPOSICION", valor)) {
        const bool manual = !tieneAuto || autoExposicion == 0.0;
        if (manual) {
            aplicar("autoexposicion", cv::CAP_PROP_AUTO_EXPOSURE, 0.25);
            aplicar("exposicion", cv::CAP_PROP_EXPOSURE, valor);
        }
    }

    std::cout << "Camara valores aplicados: brillo=" << cam.get(cv::CAP_PROP_BRIGHTNESS)
              << " contraste=" << cam.get(cv::CAP_PROP_CONTRAST)
              << " saturacion=" << cam.get(cv::CAP_PROP_SATURATION)
              << " gamma=" << cam.get(cv::CAP_PROP_GAMMA)
              << " ganancia=" << cam.get(cv::CAP_PROP_GAIN)
              << " exposicion=" << cam.get(cv::CAP_PROP_EXPOSURE)
              << " autoexposicion=" << cam.get(cv::CAP_PROP_AUTO_EXPOSURE) << std::endl;
    std::cout << "  Opcional: BOLICHEIA_EXPOSICION (DSHOW: log2 s, -4 = 1/16 s), "
                 "BOLICHEIA_GANANCIA, BOLICHEIA_BRILLO, BOLICHEIA_CONTRASTE, "
                 "BOLICHEIA_GAMMA, BOLICHEIA_SATURACION, BOLICHEIA_AUTO_EXPOSICION (0/1)"
              << std::endl;
}

// Se abre con DirectShow (DSHOW): el backend MSMF de OpenCV usa Media
// Foundation con un hilo asincrono y, cuando el dispositivo falla o se
// desconecta, deja el proceso sin respuesta (fallo fatal). Con DSHOW la
// perdida de la camara solo devuelve un error y se puede reconectar.
bool abrirCamara(cv::VideoCapture& cam) {
    camaraAbiertaIndice = -1;
    for (int indice : ordenCamaras()) {
        try {
            cam.release();
            cam.open(indice, cv::CAP_DSHOW);
            if (!cam.isOpened()) cam.open(indice);
            if (!cam.isOpened()) continue;
            // En DirectShow el formato se pide ANTES de la resolucion.
            cam.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
            cam.set(cv::CAP_PROP_FRAME_WIDTH, CAMARA_ANCHO);
            cam.set(cv::CAP_PROP_FRAME_HEIGHT, CAMARA_ALTO);
            cam.set(cv::CAP_PROP_FPS, CAMARA_FPS);
            aplicarAjustesCamara(cam);
            std::cout << "Camara abierta: indice " << indice << " a "
                      << (int)cam.get(cv::CAP_PROP_FRAME_WIDTH) << "x"
                      << (int)cam.get(cv::CAP_PROP_FRAME_HEIGHT) << " @ "
                      << cam.get(cv::CAP_PROP_FPS) << " FPS pedidos a la camara"
                      << std::endl;
            camaraAbiertaIndice = indice;
            const auto& nombres = listaNombresCamaras();
            std::ofstream(pista::archivo(ARCHIVO_CAMARA_EN_USO), std::ios::trunc)
                << (indice < (int)nombres.size() ? nombres[indice]
                                                 : "indice " + std::to_string(indice))
                << "\n";
            return true;
        } catch (const cv::Exception& e) {
            std::cout << "Camara " << indice << ": " << e.what() << std::endl;
        }
    }
    return false;
}

#ifdef _WIN32
// Una sola copia de cada pista: si ya esta abierta, se trae al frente.
bool pistaYaAbierta() {
    const std::wstring nombre = L"Local\\BolicheIA_Pista" + std::to_wstring(pista::numero());
    static HANDLE mutex = CreateMutexW(nullptr, FALSE, nombre.c_str());
    return mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS;
}

bool pista2Abierta() {
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\BolicheIA_Pista2");
    if (!m) return false;
    CloseHandle(m);
    return true;
}

// La Pista 1 abre la Pista 2: el mismo .exe con BOLICHEIA_PISTA=2 y su
// propia consola (minimizada).
void abrirPista2() {
    wchar_t ruta[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, ruta, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    std::wstring linea = L"\"" + std::wstring(ruta, n) + L"\"";
    SetEnvironmentVariableW(L"BOLICHEIA_PISTA", L"2");
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(ruta, linea.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE,
                       nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        std::cout << "Pista 2 abierta (proceso " << pi.dwProcessId << ")" << std::endl;
    } else {
        std::cout << "No se pudo abrir la Pista 2 (error " << GetLastError() << ")"
                  << std::endl;
    }
    SetEnvironmentVariableW(L"BOLICHEIA_PISTA", nullptr);
}
#endif

} // namespace

void procesarVideo() {
#ifdef _WIN32
    // COM es necesario para enumerar las camaras por nombre (DirectShow).
    const HRESULT comIniciado = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // Dos pistas en una PC: cada pista es un proceso con sus ventanas.
    (void)pista::numero();
    if (pista::varias()) {
        SetConsoleTitleW(pista::ancho(pista::titulo("Consola")).c_str());
        if (pistaYaAbierta()) {
            std::cout << "La " << pista::nombrePorDefecto(pista::numero())
                      << " ya esta abierta." << std::endl;
            HWND tab = FindWindowW(nullptr, pista::ancho(pista::titulo("Tablero")).c_str());
            if (tab) SetForegroundWindow(tab);
            if (SUCCEEDED(comIniciado)) CoUninitialize();
            return;
        }
    }
    // Se enumeran al arrancar para dejar claro en consola que camara se usara.
    (void)ordenCamaras();
    if (pista::varias() && pista::numero() == 1 && !pista2Abierta()) abrirPista2();
#endif
    // ------------------------------------------------------------------
    // El tablero debe ser lo primero que se ve: se crea y muestra antes de
    // cargar el modelo, preguntar la configuracion o conectar la camara.
    // ------------------------------------------------------------------
    const RepartoPantallas reparto = repartirPantallas();
    std::cout << "Tablero fullscreen en "
              << (reparto.tableroEnSecundario ? "monitor secundario" : "monitor principal")
              << ": " << reparto.monitorTablero.width << "x" << reparto.monitorTablero.height
              << " @ " << reparto.monitorTablero.x << "," << reparto.monitorTablero.y
              << " | camara en monitor principal (" << reparto.monitorCamara.width << "x"
              << reparto.monitorCamara.height << ")" << std::endl;

    VentanasJuego ventanas;
    ventanas.crear(reparto);

    int ultimoTiro = -1;          // pinos caidos en el ultimo tiro
    int pinosEnPie = 0;           // pinos detectados en pie ahora mismo
    BowlingGame juego;            // partida por defecto mientras se configura

    // Nombre de la pista (tecla N lo cambia); solo se muestra con 2 pistas.
    std::string nombrePista = pista::leerNombre();
    auto datosDePista = [&](DatosTablero& d) {
        if (!pista::varias()) return;
        d.nombrePista = nombrePista;
        d.teclado = ventanas.tieneTeclado() ? 1 : 0;
    };
    {
        DatosTablero d;
        datosDePista(d);
        ventanas.mostrarTablero(juego, d);
    }
    ventanas.esperarTecla(1);

    // ------------------------------------------------------------------
    // Preguntas de inicio en la interfaz: cantidad de jugadores (de 1 a 8)
    // y el nombre de cada uno.
    // ------------------------------------------------------------------
    // Zona donde se centra la configuracion (con 2 pistas, la mitad de esta).
    const cv::Rect zonaConfiguracion = pista::varias() && !reparto.zonaPista.empty()
                                           ? reparto.zonaPista
                                           : reparto.monitorTablero;
    // No es const: R puede reiniciar con jugadores nuevos.
    std::vector<std::string> nombres = pedirConfiguracionInterfaz(zonaConfiguracion);
    juego = BowlingGame(nombres);
    ventanas.ajustarEscala((int)nombres.size());

    {
        DatosTablero d;
        datosDePista(d);
        ventanas.mostrarTablero(juego, d);
    }
    ventanas.esperarTecla(1);

    // ------------------------------------------------------------------
    // Motor de inferencia: ONNX Runtime con CUDA Execution Provider
    // (la inferencia corre en la RTX 3050, no en la grafica integrada)
    // ------------------------------------------------------------------
    // Version desplegada: bolos.onnx junto al .exe (carpeta de trabajo). Si no
    // esta, la ruta del proyecto con la que se compilo.
    const std::string rutaModelo =
        std::ifstream("bolos.onnx").good() ? std::string("bolos.onnx")
                                           : std::string(BOLICHE_MODEL_PATH);
    std::cout << "Modelo: " << rutaModelo << std::endl;
    DetectorYolo detector(rutaModelo, true);

    // Segundo modelo solo de pinos con la camara A COLOR (pinos.onnx, ver
    // configuracion.h). Si no esta, los pinos siguen saliendo de bolos.onnx.
    std::unique_ptr<DetectorYolo> detectorPinos;
    float umbralPinoColor = UMBRAL_PINO_COLOR;
    {
        const char* usar = std::getenv("BOLICHEIA_PINOS_COLOR");
        const bool desactivado = usar && std::string(usar) == "0";
        // Junto al .exe (version desplegada) o en la carpeta del proyecto.
        const std::string rutaPinos = std::ifstream("pinos.onnx").good()
                                          ? std::string("pinos.onnx")
                                          : std::string(BOLICHE_PINOS_PATH);
        if (!desactivado && std::ifstream(rutaPinos).good()) {
            try {
                detectorPinos = std::make_unique<DetectorYolo>(rutaPinos, true);
                if (detectorPinos->clases() != 1) {
                    std::cout << "AVISO: pinos.onnx tiene " << detectorPinos->clases()
                              << " clases (se esperaba 1). Se ignora." << std::endl;
                    detectorPinos.reset();
                }
            } catch (const std::exception& e) {
                std::cout << "AVISO: no se pudo cargar pinos.onnx (" << e.what()
                          << "). Los pinos salen de bolos.onnx." << std::endl;
                detectorPinos.reset();
            }
        }
        if (const char* u = std::getenv("BOLICHEIA_UMBRAL_PINO_COLOR")) {
            const float v = (float)std::atof(u);
            if (v > 0.0f && v < 1.0f) umbralPinoColor = v;
        }
        std::cout << "Pinos: "
                  << (detectorPinos ? "modelo a color pinos.onnx (umbral " +
                                          std::to_string(umbralPinoColor) + ")"
                                    : std::string("bolos.onnx"))
                  << std::endl;
    }

    // Modo de luz de la pista (tecla L): luz AZUL = camara a color, pinos de
    // pinos.onnx y franjas rojas; luz BLANCA = camara en B/N y todo como la
    // version estable. Se recuerda en luz_pista.txt junto al .exe;
    // BOLICHEIA_LUZ=azul|blanca manda sobre el archivo.
    bool luzAzulModo = LUZ_AZUL_POR_DEFECTO;
    {
        std::string valor;
        if (const char* e = std::getenv("BOLICHEIA_LUZ")) valor = e;
        else {
            std::ifstream archivo(pista::archivo("luz_pista.txt"));
            archivo >> valor;
        }
        for (char& c : valor) c = (char)std::tolower((unsigned char)c);
        if (valor.rfind("azul", 0) == 0) luzAzulModo = true;
        else if (valor.rfind("blanca", 0) == 0) luzAzulModo = false;
        std::cout << "Luz de pista: " << (luzAzulModo ? "AZUL (camara a color)"
                                                     : "BLANCA (camara B/N)")
                  << std::endl;
    }
    const int ANCHO = detector.anchoEntrada();
    const int ALTO = detector.altoEntrada();

    // Estado del seguimiento y de la deteccion
    SeguimientoTiros seguimiento;
    ValidadorPinos validador;
    DetectorBarra detectorBarra;   // barra por movimiento (camara en B/N)
    bool hayBarra = false;         // la barra barredora esta en escena
    bool barraPorMovimiento = false; // la barra se vio por movimiento
    bool barraPorIA = false;       // la barra se acepto de la IA (clase 2)
    bool hayBola = false;          // la bola (cuadro azul) esta en escena
    bool luzAzul = false;          // hay dominante azul (luces LED de la pista)
    bool pausaMaquina = false;     // la maquina recoloca pinos tras un tiro
    cv::Rect barraDetectada;       // barra vista por color (la IA no la detecta)
    double ms_ia_promedio = 0.0;

    // Diagnostico en vivo: cambios de estado que se registran en consola
    int contador_cuadros = 0;
    int pinosValidadosPrevios = -1;
    bool barraPrevia = false;
    bool bolaPrevia = false;

    // ------------------------------------------------------------------
    // Camara. Si no esta disponible al iniciar se reintenta sin cerrar la
    // aplicacion: el tablero debe seguir visible.
    // ------------------------------------------------------------------
    cv::VideoCapture cam;
    bool camaraViva = abrirCamara(cam);
    if (!camaraViva) {
        std::cout << "Camara: no disponible al iniciar. Se reintentara..." << std::endl;
    }
    int64_t ultimoIntento = 0;

    // ------------------------------------------------------------------
    // Captura de depuracion: se activa con la variable de entorno
    // BOLICHEIA_DEBUG=1. Guarda en la carpeta "depuracion" los cuadros del
    // tiro y del barrido (con 60 cuadros de pre-roll) para poder ajustar la
    // deteccion de la barra sin adivinar. No modifica la logica normal.
    // ------------------------------------------------------------------
    bool depurarCuadros = false;
    {
        const char* envDebug = std::getenv("BOLICHEIA_DEBUG");
        depurarCuadros = (envDebug != nullptr) && (std::string(envDebug) == "1");
        if (depurarCuadros) {
            std::filesystem::create_directories(pista::archivo("depuracion"));
            std::cout << "DEBUG: captura de cuadros activada (carpeta depuracion)" << std::endl;
        }
    }
    std::deque<std::vector<uchar>> bufferDebug;
    std::vector<uchar> jpgDebug;
    bool grabandoDebug = false;
    int64_t inicioDebugMs = 0;
    int64_t finDebugMs = 0;
    int capturaDebug = 0;

    // Tras registrar un tiro se dejan de buscar pinos durante el ciclo de la
    // maquina (MS_PAUSA_MAQUINA): si se cuentan los pinos que baja, el rack
    // queda inflado y el tiro siguiente se registra mal. La barra se sigue
    // procesando durante la pausa para no perder el cambio de tiro.
    int64_t ignorarPinosHastaMs = 0;

    // Cache del primer tiro del frame: pinos en pie que dejo ese tiro
    // (pinosEnPieEsperados). El segundo tiro se mide contra esta base:
    // caidos = cache - enPie detectado tras el segundo tiro. Solo es valido
    // para el tiro siguiente del mismo jugador y frame.
    CachePrimerTiro cache;
    // Ultimo cuadro con la bola en escena: la pausa del primer tiro no se
    // dispara a mitad del tiro de la bola, sino cuando la barra queda sola.
    int64_t ultimaBolaAppMs = -1000000;

    // Aviso para el operador (p. ej. conteo imposible descartado). Se borra
    // al registrar el siguiente tiro, automatico o manual.
    std::string alertaHUD;

    // Bola vista durante la pausa de acomodo: ese tiro no se puede medir
    // (no se cuentan pinos). Se avisa una vez por pausa al operador.
    int cuadrosBolaEnPausa = 0;
    bool avisoBolaEnPausa = false;

    // Verificacion del primer tiro al terminar la pausa de acomodo: si la
    // maquina dejo mas pinos de los esperados, el primer tiro se corrige.
    VerificadorAcomodo verificador;
    bool pausaPrevia = false;

    // Tecla C: corregir el ultimo tiro registrado. Tras C se espera el valor
    // (0-9 o T = 10). ESC cancela la correccion (no cierra la app).
    bool modoCorreccion = false;
    int64_t correccionDesdeMs = 0;

    // Aviso grande para los jugadores (ESPERE / TU TURNO / TIRO EN CURSO).
    CalculadorAviso calculadorAviso;
    AvisoPista avisoPista;

    // Resultado grande del tiro recien registrado (~2 s).
    AvisoPista resultadoTiro;
    int64_t resultadoHastaMs = 0;
    // Tiro dudoso (conteo imposible o bola en la pausa): "REVISANDO TIRO..."
    // y la casilla en naranja hasta que se capture, corrija o registre otro.
    bool revisandoTiro = false;
    // Que pino (1-10) esta en pie, para el diagrama del tablero. Se aprende
    // solo cuando se ven los 10 pinos quietos.
    MapaPinos mapaPinos(MAPA_PINOS_ESPEJO, MAPA_PINOS_ATRAS_ARRIBA);
    // R y ESC se confirman con una segunda pulsacion dentro de 3 s.
    ConfirmacionTecla confirmacion;
    std::string textoConfirmacion;
    // Todos los atajos piden contrasena (ver clave_atajos.h).
    ClaveAtajos claveAtajos(ClaveAtajos::claveConfigurada(CLAVE_ATAJOS), ClaveAtajos::ARCHIVO);
    // Pausa del juego (tecla P): la vision no cuenta ni registra nada.
    bool pausaJuego = false;
    // Tecla N: escribir el nombre nuevo de la pista. Tecla V: menu de camaras.
    pista::EntradaNombre entradaNombre;
    bool menuCamara = false;
    // Tecla R: pregunta si la partida nueva es con jugadores nuevos.
    bool preguntaReinicio = false;
    int64_t preguntaReinicioDesdeMs = 0;
    int64_t menuCamaraDesdeMs = 0;
    // Lee una tecla y la pasa por la contrasena.
    auto leerTecla = [&](int ms) {
        const int cruda = ventanas.esperarTecla(ms);
        // TAB: el teclado pasa a la otra pista (no pide clave).
        if (cruda == 9 && pista::varias() && !claveAtajos.pidiendo()) {
            if (!ventanas.activarOtraPista()) alertaHUD = "La otra pista no esta abierta";
            return -1;
        }
        // Escribiendo el nombre de la pista o eligiendo camara: ya se dio la
        // clave, las teclas van directo.
        if (entradaNombre.activa() || menuCamara || preguntaReinicio) return cruda;
        const int t = claveAtajos.filtrar(cruda, ahoraMs());
        if (!claveAtajos.mensaje().empty()) {
            alertaHUD = claveAtajos.mensaje();
            std::cout << alertaHUD << std::endl;
        }
        return t;
    };

    auto mostrarResultado = [&]() {
        int pinos = -1;
        const TipoResultado tipo = tipoUltimoTiro(juego, pinos);
        resultadoTiro = avisoResultado(tipo, pinos);
        resultadoHastaMs = ahoraMs() + MS_RESULTADO;
        revisandoTiro = false;
    };
    // Aviso que se dibuja (tablero y camara) segun las prioridades.
    auto avisoEnPantalla = [&](int64_t ahora) {
        if (!textoConfirmacion.empty() && !confirmacion.activa(ahora)) {
            if (alertaHUD == textoConfirmacion) alertaHUD.clear();
            textoConfirmacion.clear();
        }
        if (claveAtajos.pidiendo()) {
            AvisoPista a;
            a.estado = AvisoPista::CONFIRMAR;
            // Con 2 pistas se ve en cual se esta tecleando la clave.
            a.texto = (pista::varias() ? nombrePista + ":  " : std::string()) +
                      claveAtajos.texto();
            return a;
        }
        if (preguntaReinicio) {
            AvisoPista a;
            a.estado = AvisoPista::CONFIRMAR;
            a.texto = "REINICIAR: NUEVOS JUGADORES?   S = si   N = no (mismos)   ESC = cancelar";
            return a;
        }
        if (entradaNombre.activa()) {
            AvisoPista a;
            a.estado = AvisoPista::CONFIRMAR;
            a.texto = "NOMBRE DE LA PISTA: " + entradaNombre.texto() +
                      "_   (ENTER guarda, ESC cancela)";
            return a;
        }
        if (pausaJuego && textoConfirmacion.empty()) {
            AvisoPista a;
            a.estado = AvisoPista::CONFIRMAR;
            a.texto = "JUEGO EN PAUSA  -  P para continuar";
            return a;
        }
        return componerAviso(avisoPista, textoConfirmacion,
                             ahora < resultadoHastaMs ? &resultadoTiro : nullptr,
                             revisandoTiro);
    };
    // Pide la segunda pulsacion de R / ESC. Devuelve true si ya se confirmo.
    auto confirmarTecla = [&](int tecla) {
        if (confirmacion.pulsar(tecla, ahoraMs())) {
            textoConfirmacion.clear();
            return true;
        }
        textoConfirmacion = confirmacion.texto();
        alertaHUD = textoConfirmacion;
        std::cout << textoConfirmacion << std::endl;
        return false;
    };
    constexpr int64_t MS_CORRECCION = 10000;

    // Vuelca los cuadros acumulados a disco (tambien al salir, para no perder
    // la captura si se cierra la app antes del final del barrido).
    auto volcarCapturaDebug = [&](const char* motivo) {
        if (bufferDebug.empty()) return;
        char sub[32];
        std::snprintf(sub, sizeof(sub), "\\captura_%03d", ++capturaDebug);
        const std::string carpetaTexto = pista::archivo("depuracion") + sub;
        const char* carpeta = carpetaTexto.c_str();
        std::error_code ec;
        std::filesystem::create_directories(carpeta, ec);
        if (ec) {
            std::cout << "DEBUG: no se pudo crear " << carpeta << std::endl;
            return;
        }
        int n = 0;
        for (const std::vector<uchar>& j : bufferDebug) {
            char ruta[160];
            std::snprintf(ruta, sizeof(ruta), "%s\\cuadro_%04d.jpg", carpeta, n++);
            std::ofstream salidaJpg(ruta, std::ios::binary);
            salidaJpg.write(reinterpret_cast<const char*>(j.data()),
                            (std::streamsize)j.size());
        }
        std::cout << "DEBUG: " << n << " cuadros guardados en " << carpeta
                  << " (" << motivo << ")" << std::endl;
        bufferDebug.clear();
    };

    // ---------------- Teclas de la pista: N (nombre) y V (camara) ----------------
    auto lineasMenuCamara = [&]() {
        std::vector<std::string> lineas;
        const auto& nombresCam = listaNombresCamaras();
        const std::string deOtra = pista::varias() ? camaraEnUsoDe(pista::otra()) : "";
        const int total = nombresCam.empty() ? 4 : std::min<int>(9, (int)nombresCam.size());
        for (int i = 0; i < total; ++i) {
            std::string l = std::to_string(i + 1) + "   ";
            l += nombresCam.empty() ? "Camara " + std::to_string(i) : nombresCam[i];
            if (!nombresCam.empty() && esCamaraVirtual(nombresCam[i])) l += "  (virtual)";
            if (i == camaraAbiertaIndice) l += "  (en uso)";
            else if (!nombresCam.empty() && !deOtra.empty() &&
                     minusculas(nombresCam[i]) == minusculas(deOtra))
                l += "  (" + pista::leerNombreDe(pista::otra()) + ")";
            lineas.push_back(l);
        }
        return lineas;
    };
    auto elegirCamara = [&](int indice) {
        camaraElegidaV = indice;
        const auto& nombresCam = listaNombresCamaras();
        const std::string nombreCam = indice < (int)nombresCam.size()
                                          ? nombresCam[indice]
                                          : "camara " + std::to_string(indice);
        if (indice < (int)nombresCam.size()) guardarCamaraPreferida(nombresCam[indice]);
        try {
            cam.release();
        } catch (const cv::Exception&) {
        }
        (void)ordenCamaras(true);
        camaraViva = abrirCamara(cam);
        if (!camaraViva) {
            alertaHUD = "No se pudo abrir " + nombreCam + " (se reintenta)";
        } else {
            alertaHUD = "Camara: " + nombreCam;
        }
        ultimoIntento = ahoraMs();
        // Otra imagen: la vision empieza de cero con lo que espera el marcador.
        detectorBarra.reiniciar();
        validador = ValidadorPinos();
        mapaPinos = MapaPinos(MAPA_PINOS_ESPEJO, MAPA_PINOS_ATRAS_ARRIBA);
        seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
        verificador.cancelar();
        std::cout << alertaHUD << std::endl;
    };
    // Partida nueva (tecla R). nuevosJugadores = se vuelve a abrir la
    // configuracion de partida (cantidad y nombres) antes de empezar.
    auto reiniciarPartida = [&](bool nuevosJugadores) {
        if (nuevosJugadores) {
            nombres = pedirConfiguracionInterfaz(zonaConfiguracion);
            juego = BowlingGame(nombres);
            ventanas.ajustarEscala((int)nombres.size());
            ventanas.traerTableroAlFrente();
        } else {
            juego.reiniciar(nombres);
        }
        seguimiento.reiniciar();
        ignorarPinosHastaMs = 0;
        cache.limpiar();
        // Partida nueva: tambien se olvidan los pinos validados, la
        // imagen anterior del detector de barra y la ultima bola.
        validador = ValidadorPinos();
        detectorBarra.reiniciar();
        ultimaBolaAppMs = -1000000;
        pinosEnPie = 0;
        pinosValidadosPrevios = -1;
        barraPrevia = false;
        bolaPrevia = false;
        cuadrosBolaEnPausa = 0;
        avisoBolaEnPausa = false;
        verificador.cancelar();
        pausaPrevia = false;
        modoCorreccion = false;
        calculadorAviso.reiniciar();
        avisoPista = AvisoPista();
        resultadoHastaMs = 0;
        revisandoTiro = false;
        pausaMaquina = false;
        pausaJuego = false;
        ultimoTiro = -1;
        alertaHUD.clear();
        std::cout << "Partida reiniciada" << std::endl;
    };
    // Atiende R (pregunta), N / V y lo que se teclea dentro de ellas.
    // true = tecla usada.
    auto atenderTeclaPista = [&](int t) -> bool {
        if (preguntaReinicio) {
            if (t == 's' || t == 'S') {
                preguntaReinicio = false;
                reiniciarPartida(true);
                alertaHUD = "Partida nueva con jugadores nuevos";
            } else if (t == 'n' || t == 'N') {
                preguntaReinicio = false;
                reiniciarPartida(false);
                alertaHUD = "Partida reiniciada con los mismos jugadores";
            } else if (t == 27 || (t < 0 && ahoraMs() - preguntaReinicioDesdeMs > 20000)) {
                preguntaReinicio = false;
                alertaHUD = "Reinicio cancelado";
            }
            return true;
        }
        if (entradaNombre.activa()) {
            const int r = entradaNombre.procesar(t);
            if (r == 1) {
                nombrePista = entradaNombre.texto();
                alertaHUD = pista::guardarNombre(nombrePista)
                                ? "Pista renombrada: " + nombrePista
                                : "Pista renombrada (no se pudo guardar el archivo)";
                std::cout << alertaHUD << std::endl;
            } else if (r == -1) {
                alertaHUD = "Nombre de la pista sin cambios";
            }
            return true;
        }
        if (menuCamara) {
            if (t == 27 || (t < 0 && ahoraMs() - menuCamaraDesdeMs > 30000)) {
                menuCamara = false;
                alertaHUD = "Seleccion de camara cancelada";
            } else if (t >= '1' && t <= '9') {
                const int indice = t - '1';
                if (indice < (int)lineasMenuCamara().size()) {
                    menuCamara = false;
                    elegirCamara(indice);
                }
            }
            return true;
        }
        if (t == 'n' || t == 'N') {
            entradaNombre.empezar();
            return true;
        }
        if (t == 'v' || t == 'V') {
#ifdef _WIN32
            listaNombresCamaras() = nombresCamaras();   // por si se conecto otra
#endif
            menuCamara = true;
            menuCamaraDesdeMs = ahoraMs();
            return true;
        }
        return false;
    };
    // Datos del tablero que dependen de la pista (nombre, teclado, menu).
    auto completarDatosPista = [&](DatosTablero& d) {
        datosDePista(d);
        if (menuCamara) {
            d.tituloMenu = (pista::varias() ? nombrePista + " - " : std::string()) +
                           "ELIGE LA CAMARA";
            d.menu = lineasMenuCamara();
        }
    };

    bool salir = false;
    cv::Mat frame;
    cv::Mat frameReducida;
    cv::Mat frameIA;
    cv::Mat frameColor;   // cuadro a color (luz azul) para pinos.onnx y las franjas
    ResultadoFranjas franjasCuadro;
    std::vector<cv::Rect> cajasFranja;   // pinos agregados por franjas (no se fusionan)
    std::vector<Deteccion> detecciones;

    while (!salir) {
        if (!camaraViva) {
            // Aviso en la ventana de la camara mientras se reintenta; en el
            // tablero se avisa que se puede elegir otra camara con V.
            DatosTablero sinCamara;
            sinCamara.aviso = avisoEnPantalla(ahoraMs());
            if (sinCamara.aviso.estado == AvisoPista::NINGUNO) {
                sinCamara.aviso.estado = AvisoPista::REVISANDO;
                sinCamara.aviso.texto = "CAMARA NO DISPONIBLE  -  V para elegir camara";
            }
            sinCamara.pinosEnPie = pinosEnPie;
            sinCamara.ultimoTiro = ultimoTiro;
            sinCamara.modoLuz = luzAzulModo ? 1 : 0;
            completarDatosPista(sinCamara);
            ventanas.mostrarTablero(juego, sinCamara);
            ventanas.mostrarAvisoCamara();

            const int t = leerTecla(200);
            if (atenderTeclaPista(t)) {
                if (camaraViva) continue;   // se eligio una camara que abrio
            } else if (t == 27) {
                if (claveAtajos.activa() || confirmarTecla(t)) { salir = true; break; }
            } else if (t >= 0) {
                confirmacion.otraTecla();
            }

            const int64_t ahora = ahoraMs();
            if (ahora - ultimoIntento < 2000) continue;
            ultimoIntento = ahora;

            camaraViva = abrirCamara(cam);
            if (camaraViva) {
                detectorBarra.reiniciar();   // no hay cuadro anterior valido
                std::cout << "Camara reconectada." << std::endl;
            }
            continue;
        }

        // Lectura protegida del cuadro
        bool leido = false;
        try {
            leido = cam.read(frame) && !frame.empty();
        } catch (const cv::Exception& e) {
            std::cout << "Camara: error al leer el cuadro: " << e.what() << std::endl;
        }
        if (!leido) {
            std::cout << "Camara: se perdio la senal. Reconectando..." << std::endl;
            camaraViva = false;
            detectorBarra.reiniciar();
            continue;
        }
        // El driver puede cambiar el formato al reiniciar: se asegura CV_8UC3
        if (frame.type() != CV_8UC3) frame.convertTo(frame, CV_8UC3);

        // Luz azul de la pista: se mide sobre el cuadro A COLOR, antes de
        // pasarlo a blanco y negro. En gris los tres canales quedan iguales
        // y el tinte azul ya no se puede detectar, por eso el realce del
        // detector y de la vista nunca se activaba.
        bool luzAzulPista = false;
        if (frame.channels() == 3) {
            const cv::Scalar m = cv::mean(frame);
            const double b = m[0], g = m[1], r = m[2];
            const double rg = (g + r) * 0.5;
            luzAzulPista = (b > 1.12 * std::max(1.0, rg)) && (b - rg > 6.0);
        }

        // Luz blanca = camara en B/N (como la version estable); luz azul = color.
        const bool camaraBN = !luzAzulModo;
        if (luzAzulModo) frameColor = frame;

        if (camaraBN) {
            cv::cvtColor(frame, frame, cv::COLOR_BGR2GRAY);
            cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
        }

        contador_cuadros++;
        // En pausa no se detecta nada: la camara se sigue mostrando, pero ni
        // el seguimiento ni el marcador reciben cuadros.
        const bool procesar_IA =
            !pausaJuego && (contador_cuadros % PROCESAR_CADA_N_CUADROS == 0);
        if (pausaJuego) {
            hayBola = false;
            hayBarra = false;
            barraDetectada = cv::Rect();
        }

        const int width = frame.cols;
        const int height = frame.rows;
        detecciones.clear();

        if (procesar_IA) {
            // La correccion se aplica sobre la imagen ya reducida al tamano de
            // entrada del modelo: mismo resultado con mucho menos coste.
            cv::resize(frame, frameReducida, cv::Size(ANCHO, ALTO), 0, 0, cv::INTER_LINEAR);
            const InfoGris info = analizarGris(frameReducida, camaraBN);
            frameIA = prepararParaIA(frameReducida, luzAzul, luzAzulPista);

            // Barra barredora por movimiento entre cuadros. Con la camara en
            // blanco y negro es la unica senal fiable: la IA confunde la
            // banda oscura inferior y no ve las barridas rapidas.
            cv::Rect barraMovimiento;
            const bool barraMov = detectorBarra.actualizar(info.gris, barraMovimiento);

            // Ejecutar la deteccion en la GPU
            detecciones = detector.detectar(frameIA, width, height, luzAzul);
            double ms_ia = detector.ultimoMs();
            if (detectorPinos && luzAzulModo) {
                // Los pinos de bolos.onnx (B/N) se cambian por los del modelo a color.
                detecciones.erase(std::remove_if(detecciones.begin(), detecciones.end(),
                                                 [](const Deteccion& d) { return d.clase == 1; }),
                                  detecciones.end());
                const std::vector<Deteccion> pinosColor =
                    detectorPinos->detectarPinosColor(frameColor, umbralPinoColor);
                detecciones.insert(detecciones.end(), pinosColor.begin(), pinosColor.end());
                ms_ia += detectorPinos->ultimoMs();
            }
            ms_ia_promedio = (ms_ia_promedio == 0.0) ? ms_ia
                                                      : (ms_ia_promedio * 0.9 + ms_ia * 0.1);

            // Cajas de pinos, bola en escena y barra
            std::vector<cv::Rect> cajasPinos;
            cajasPinos.reserve(detecciones.size());
            hayBola = false;
            hayBarra = barraMov;
            barraPorMovimiento = barraMov;
            barraPorIA = false;
            barraDetectada = cv::Rect();

            // El detector de movimiento trabaja en el tamano del modelo: se
            // lleva la caja a las coordenadas del cuadro real.
            if (barraMov) {
                const double bx = width / (double)ANCHO;
                const double by = height / (double)ALTO;
                barraDetectada = cv::Rect((int)std::lround(barraMovimiento.x * bx),
                                          (int)std::lround(barraMovimiento.y * by),
                                          (int)std::lround(barraMovimiento.width * bx),
                                          (int)std::lround(barraMovimiento.height * by));
            }

            for (const Deteccion& d : detecciones) {
                if (d.clase == 1) {
                    // Solo cajas con forma de pino en pie: las tumbadas, las
                    // gigantes y las de la maquina son los "pinos fantasma".
                    if (cajaPinoPlausible(d.box, width, height)) cajasPinos.push_back(d.box);
                } else if (d.clase == 0) {
                    if (cajaBolaPlausible(d.box, width, height)) hayBola = true;
                } else if (d.clase == 2 && barraIAPlausible(d.box, width, height)) {
                    // La IA solo aporta si la caja parece una barra real.
                    hayBarra = true;
                    barraPorIA = true;
                    if (barraDetectada.empty()) barraDetectada = d.box;
                }
            }

            // Luz azul: los pinos se guian por las franjas rojas del cuello
            // (vision/franjas_pinos.h). Un par de franjas sin caja de la IA es
            // un pino tapado o perdido en el azul: se agrega su caja, sin
            // pasar de los pinos que espera el marcador.
            franjasCuadro = ResultadoFranjas();
            if (luzAzulModo && !frameColor.empty()) {
                int tope = juego.pinosEnPieEsperados();
                if (tope < 0 || tope > 10) tope = 10;
                franjasCuadro = pinosPorFranjas(frameColor, cajasPinos, tope);
                cajasFranja.clear();
                for (const cv::Rect& r : franjasCuadro.cajasNuevas) {
                    if (!cajaPinoPlausible(r, width, height)) continue;
                    cajasPinos.push_back(r);
                    cajasFranja.push_back(r);
                }
            } else {
                cajasFranja.clear();
            }
            // Protegidas = no se fusionan en el validador: las cajas nuevas y
            // las de la IA que tienen SU PROPIO cuello. Dos cajas con cuellos
            // distintos son dos pinos aunque una parezca la mitad de la otra
            // (el 5 detras del 1, el 9 detras del 3).
            {
                std::vector<cv::Rect> protegidas = cajasFranja;
                if (luzAzulModo)
                    protegidas.insert(protegidas.end(), franjasCuadro.cajasConCuello.begin(),
                                      franjasCuadro.cajasConCuello.end());
                validador.protegerCajas(protegidas);
            }

            // La barra real es azul con rayas magenta: si la IA no la ve,
            // se busca su firma de color en la imagen real. Con la camara en
            // blanco y negro esa firma no existe: manda el movimiento.
            if (!hayBarra && !camaraBN && BARRA_POR_COLOR) {
                cv::Rect barraColor;
                if (detectarBarra(frameReducida, barraColor, info)) {
                    hayBarra = true;
                    // El detector trabaja en el tamano del modelo: se lleva a
                    // las coordenadas del cuadro real para dibujarla bien.
                    const double bx = width / (double)ANCHO;
                    const double by = height / (double)ALTO;
                    barraDetectada = cv::Rect((int)std::lround(barraColor.x * bx),
                                              (int)std::lround(barraColor.y * by),
                                              (int)std::lround(barraColor.width * bx),
                                              (int)std::lround(barraColor.height * by));
                }
            }

            const int64_t ahora = ahoraMs();

            // Primer tiro: la primera vez que se ve la barra (y la bola ya
            // salio de escena) se inicia la pausa de deteccion, para que el
            // barrido no contamine el conteo ni fabric puntos erroneos.
            // Se esperan 2 s desde la ultima bola: con 1 s la barra podia
            // aparecer mientras los pinos todavia estaban cayendo y la pausa
            // congelaba el conteo antes de registrar la caida (tiro contado
            // como 0). Con 2 s la caida ya se registro (MS_ESTABLE_CAIDA).
            if (hayBola) ultimaBolaAppMs = ahora;
            if (hayBarra && !barraPrevia &&
                juego.jugadorActual().numeroTiro() == 1 &&
                ahora >= ignorarPinosHastaMs &&
                (ahora - ultimaBolaAppMs) > 2000) {
                ignorarPinosHastaMs = ahora + MS_PAUSA_MAQUINA;
                std::cout << "Pausa de deteccion iniciada por la barra (primer tiro)"
                          << std::endl;
            }

            // Pausa posterior al tiro: la maquina baja a recolocar los pinos
            // que quedaron. Durante ese ciclo no se cuentan pinos, pero la
            // barra se sigue procesando para confirmar el cambio de tiro.
            if (ignorarPinosHastaMs > 0 && ahora >= ignorarPinosHastaMs)
                ignorarPinosHastaMs = 0;
            pausaMaquina = (ahora < ignorarPinosHastaMs);

            // Bola durante la pausa (2+ cuadros seguidos, como el armado del
            // tiro): la maquina normalmente no deja tirar en este ciclo, asi
            // que es un caso raro; si pasa, el tiro no se cuenta solo.
            if (pausaMaquina && hayBola) {
                ++cuadrosBolaEnPausa;
                if (cuadrosBolaEnPausa >= SeguimientoTiros::CUADROS_BOLA && !avisoBolaEnPausa) {
                    avisoBolaEnPausa = true;
                    alertaHUD = "Bola durante la pausa de acomodo: si fue un tiro, "
                                "ingresalo con el teclado";
                    revisandoTiro = true;
                    std::cout << "AVISO: " << alertaHUD << std::endl;
                }
            } else {
                cuadrosBolaEnPausa = 0;
            }
            if (!pausaMaquina) avisoBolaEnPausa = false;

            // Solo cuentan los pinos validados durante 0.5 s, maximo 10.
            // Durante el barrido no se descartan (la barra los tapa).
            int pinosRack = -1;
            int pinosAhora = -1;
            int64_t msUltimoPino = -1;
            if (!pausaMaquina) {
                pinosEnPie = validador.actualizar(cajasPinos, ahora, hayBarra);

                // Pinos que se estan viendo de verdad ahora: es lo que mide el
                // rack cuando baja la barra (el conteo normal sigue 1.3 s con
                // los caidos).
                pinosRack = validador.enPieRecientes(ahora, MS_RACK);
                pinosAhora = validador.enPieRecientes(ahora, MS_CAIDA);
                // Con un tiro en curso no se aplica la tolerancia larga: un
                // pino que desaparece es un pino derribado y debe contar en
                // el tiro. Solo se esperan 250 ms para descartar parpadeos.
                if (seguimiento.tiroEnCurso()) {
                    const int pinosTiro = validador.enPieRecientesTiro(ahora);
                    pinosAhora = std::min(pinosAhora, pinosTiro);
                }
                const int64_t ultimaVista = validador.ultimaVistaMs();
                msUltimoPino = (ultimaVista > 0) ? (ahora - ultimaVista) : -1;

                // Diagrama del tablero: cajas de los pinos validados que la
                // IA ve ahora mismo.
                std::vector<cv::Rect> cajasEnPie;
                for (const ValidadorPinos::Pino& p : validador.pines())
                    if (p.confirmado && (ahora - p.ultimaVistaIAms) <= MS_CAIDA)
                        cajasEnPie.push_back(p.box);
                const bool aprendido = mapaPinos.listo();
                mapaPinos.actualizar(cajasEnPie, ahora, false);
                if (!aprendido && mapaPinos.listo())
                    std::cout << "Diagrama de pinos: posiciones aprendidas (10 pinos a la vista)"
                              << std::endl;
            }

            // Cambios de estado: sirven para ver en consola por que no registra
            if (pinosEnPie != pinosValidadosPrevios) {
                std::cout << "Pinos validados: " << pinosEnPie << "/10 (validando "
                          << validador.validando() << ", cajas IA " << cajasPinos.size()
                          << ")" << std::endl;
                pinosValidadosPrevios = pinosEnPie;
            }
            if (hayBarra != barraPrevia) {
                const char* fuente = barraPorMovimiento ? " (movimiento)"
                                     : barraPorIA     ? " (IA)"
                                                      : "";
                std::cout << "Barra: " << (hayBarra ? "visible" : "fuera")
                          << (barraPorMovimiento || barraPorIA ? fuente : "") << std::endl;
                barraPrevia = hayBarra;
            }
            if (hayBola != bolaPrevia) {
                std::cout << "Bola: " << (hayBola ? "visible" : "fuera") << std::endl;
                bolaPrevia = hayBola;
            }

            // Tope de pinos en pie segun el marcador: impide que pinos ya
            // caidos (detecciones fantasma) inflen el rack del tiro actual.
            int maxEnPie = juego.pinosEnPieEsperados();
            if (maxEnPie < 0 || maxEnPie > 10) maxEnPie = 10;

            // Base del segundo tiro: los pinos en pie que dejo el primer
            // tiro, guardados en cache. La deteccion del segundo tiro se
            // compara contra ella para registrar los verdaderos caidos.
            const int pieCache = cache.pieParaTiroActual(juego);

            // El seguimiento se actualiza tambien durante la pausa: solo
            // procesa la barra, sin contar pinos.
            const int pinosCaidos =
                seguimiento.actualizar(pinosEnPie, hayBola, hayBarra, ahora, pinosRack,
                                       pinosAhora, msUltimoPino, maxEnPie, pausaMaquina,
                                       pieCache);

            std::string cierre;
            if (seguimiento.tomarUltimoCierre(cierre)) std::cout << cierre << std::endl;

            // Los puntos se registran al caer los pinos, sin esperar la barra.
            if (pinosCaidos >= 0) {
                std::string mensaje;
                // registrarConCache confirma antes un cambio de turno
                // pendiente, asi el cache queda con el jugador que tiro.
                if (registrarConCache(juego, cache, pinosCaidos, false, mensaje)) {
                    ultimoTiro = pinosCaidos;
                    alertaHUD.clear();
                    mostrarResultado();
                    if (seguimiento.registroSinBola()) {
                        alertaHUD = "Canaleta (0) por el ciclo de la barra, sin ver la bola. "
                                    "Si no hubo tiro, corrige con C";
                        std::cout << "AVISO: " << alertaHUD << std::endl;
                    }
                    if (seguimiento.registroAlReanudar()) {
                        // El tiro se cerro al terminar la pausa: la maquina
                        // ya recoloco los pinos, no se abre otra pausa.
                        std::cout << mensaje << " (al terminar la pausa)" << std::endl;
                    } else {
                        ignorarPinosHastaMs = ahora + MS_PAUSA_MAQUINA;
                        std::cout << mensaje << " (pausa de acomodo "
                                  << (MS_PAUSA_MAQUINA / 1000) << " s)" << std::endl;
                    }
                } else {
                    // Conteo imposible: no se toca el marcador. El tiro si
                    // ocurrio, asi que la maquina igual recoloca los pinos:
                    // se aplica la pausa de acomodo para no contar ese ciclo.
                    if (!seguimiento.registroAlReanudar())
                        ignorarPinosHastaMs = ahora + MS_PAUSA_MAQUINA;
                    alertaHUD = mensaje;
                    revisandoTiro = true;
                    std::cout << "AVISO: " << mensaje << std::endl;
                }
            }

            // ----------------------------------------------------------
            // Verificacion tras el acomodo (solo primer tiro abierto). Al
            // terminar la pausa la maquina ya bajo los pinos que quedaron:
            // si se ven MAS de los esperados, el primer tiro se conto de mas.
            // ----------------------------------------------------------
            if (pausaPrevia && !pausaMaquina) {
                const int esperado = cache.pieParaTiroActual(juego);
                if (esperado >= 1 && esperado <= 9) verificador.iniciar(ahora, esperado);
            }
            pausaPrevia = pausaMaquina;
            if (!pausaMaquina && verificador.activo()) {
                const int vistos = verificador.actualizar(
                    pinosRack, hayBola, hayBarra, seguimiento.tiroEnCurso(), ahora);
                if (vistos > verificador.esperados()) {
                    std::string mensaje;
                    if (juego.corregirPrimerTiro(10 - vistos, mensaje)) {
                        cache.pie = vistos;
                        ultimoTiro = 10 - vistos;
                        alertaHUD = mensaje + " (tras el acomodo se ven " +
                                    std::to_string(vistos) + " pinos)";
                        std::cout << alertaHUD << std::endl;
                    }
                } else if (vistos >= 0 && vistos < verificador.esperados()) {
                    std::cout << "Acomodo: se ven " << vistos << " pinos y se esperaban "
                              << verificador.esperados()
                              << " (no se corrige hacia arriba)" << std::endl;
                }
            }

            // Aviso para los jugadores: esperar o tirar.
            avisoPista = calculadorAviso.actualizar(
                ahora, juego.juegoTerminado(), juego.jugadorActual().nombre, pausaMaquina,
                pausaMaquina ? (ignorarPinosHastaMs - ahora) : 0, hayBarra,
                seguimiento.tiroEnCurso(), pinosRack);

            // La barra solo confirma que el tiro termino: hasta ahora no se
            // toca el marcador, solo se avanza el turno si el frame se cerro.
            if (seguimiento.tomarCambioTurno()) {
                if (juego.confirmarCambioTurno()) {
                    const Jugador& sig = juego.jugadorActual();
                    std::cout << "Cambio de tiro confirmado: " << sig.nombre;
                    if (sig.frameActual() >= 0)
                        std::cout << " (frame " << (sig.frameActual() + 1) << ", tiro "
                                  << sig.numeroTiro() << ")";
                    std::cout << std::endl;
                }
            }

            // ----------------------------------------------------------
            // Captura de depuracion (BOLICHEIA_DEBUG=1). Guarda el cuadro
            // reducido en JPEG: 60 cuadros de pre-roll desde que aparece la
            // bola y luego hasta 4 s despues de ver la barra. Sirve para
            // revisar como se ve realmente el barrido y ajustar el detector.
            // ----------------------------------------------------------
            if (depurarCuadros) {
                jpgDebug.clear();
                cv::imencode(".jpg", frameReducida, jpgDebug,
                             {cv::IMWRITE_JPEG_QUALITY, 88});
                bufferDebug.push_back(std::move(jpgDebug));

                if (hayBola) {
                    if (!grabandoDebug) {
                        grabandoDebug = true;
                        inicioDebugMs = ahora;
                        std::cout << "DEBUG: captura iniciada" << std::endl;
                    }
                    finDebugMs = ahora + 12000;   // 12 s despues de la ultima bola
                } else if (grabandoDebug && hayBarra) {
                    finDebugMs = ahora + 4000;    // 4 s despues de ver la barra
                }
                if (grabandoDebug && (ahora - inicioDebugMs) > 25000) {
                    finDebugMs = ahora;           // tope por si la bola no sale
                }

                // Fuera de la grabacion solo se conservan los ultimos 60 cuadros.
                if (!grabandoDebug) {
                    while (bufferDebug.size() > 60) bufferDebug.pop_front();
                }

                if (grabandoDebug && ahora >= finDebugMs) {
                    volcarCapturaDebug("fin de captura");
                    grabandoDebug = false;
                }
            }

            if (contador_cuadros % 30 == 0) {
                std::cout << "IA: " << ms_ia_promedio << " ms/frame ("
                          << 1000.0 / ms_ia_promedio << " FPS) | " << detector.dispositivo()
                          << " | pinos validados: " << pinosEnPie << "/10"
                          << " | validando: " << validador.validando()
                          << " | cajas IA: " << detecciones.size()
                          << " (pino " << cajasPinos.size() << ", bola " << (hayBola ? 1 : 0)
                          << ", barra " << (hayBarra ? 1 : 0) << ")"
                          << " | rack: " << seguimiento.rack()
                          << " sinBarra: " << seguimiento.ultimoSinBarra()
                          << " puntos: " << (seguimiento.pendiente() ? "si" : "no")
                          << " tiro: " << (seguimiento.tiroEnCurso() ? "si" : "no")
                          << " cambio: " << (juego.cambioTurnoPendiente() ? "pendiente" : "no")
                          << " | luz azul: "
                          << ((luzAzul || luzAzulPista) ? "si (correccion activa)" : "no");
                if (barraPorMovimiento) std::cout << " | barra movimiento";
                else if (!barraDetectada.empty()) std::cout << " | barra visual";
                std::cout << std::endl;
                if (seguimiento.pendiente()) {
                    std::cout << "   Puntos pendientes de barra: antes="
                              << seguimiento.antesPendiente()
                              << " despues=" << seguimiento.despuesPendiente() << std::endl;
                }
                if (juego.cambioTurnoPendiente()) {
                    std::cout << "   Cambio de tiro pendiente: esperando la barra "
                                 "(Enter/Espacio para confirmar a mano)"
                              << std::endl;
                }
                // Cajas de los pinos que sigue el validador (validados y en curso)
                for (const ValidadorPinos::Pino& p : validador.pines()) {
                    std::cout << "   pino " << (p.confirmado ? "OK " : ".. ")
                              << "(" << p.box.x << "," << p.box.y << ","
                              << p.box.width << "," << p.box.height << ")"
                              << " visto=" << p.vistoMs << "ms"
                              << " prog=" << (int)(p.progreso * 100) << "%" << std::endl;
                }
            }
        }

        // ------------------------------------------------------------------
        // Interfaz: tablero fullscreen y ventana de la camara con el HUD
        // ------------------------------------------------------------------
        EstadoVista estado;
        estado.pinosEnPie = pinosEnPie;
        estado.validando = validador.validando();
        estado.esperados = juego.pinosEnPieEsperados();
        estado.ultimoTiro = ultimoTiro;
        estado.msIA = ms_ia_promedio;
        estado.hayBola = hayBola;
        estado.hayBarra = hayBarra;
        estado.tiroEnCurso = seguimiento.tiroEnCurso();
        estado.puntosRegistrados = seguimiento.puntosPendientes();
        estado.cambioPendiente = juego.cambioTurnoPendiente();
        estado.pausaMaquina = pausaMaquina;
        estado.luzAzul = luzAzul || luzAzulPista;
        estado.camaraBN = !luzAzulModo;
        if (luzAzulModo) {
            for (const CuelloPino& c : franjasCuadro.cuellos) estado.cuellos.push_back(c.zona());
            estado.cajasFranja = cajasFranja;
            estado.cuellosConfirmados = franjasCuadro.confirmadas;
        }
        estado.alerta = alertaHUD;
        const AvisoPista avisoMostrado = avisoEnPantalla(ahoraMs());
        estado.aviso = avisoMostrado;

        DatosTablero datosTablero;
        datosTablero.aviso = avisoMostrado;
        datosTablero.revisando = revisandoTiro;
        datosTablero.pinosEnPie = pinosEnPie;
        datosTablero.ultimoTiro = ultimoTiro;
        datosTablero.mapaListo = mapaPinos.listo();
        datosTablero.modoLuz = luzAzulModo ? 1 : 0;
        datosTablero.pinos = mapaPinos.estado();
        completarDatosPista(datosTablero);
        ventanas.mostrarTablero(juego, datosTablero);
        ventanas.mostrarCamara(frame, detecciones, validador.pines(), barraDetectada,
                               juego, estado, detector.dispositivo());
        if (contador_cuadros == 1 || contador_cuadros == 30) {
            // Prioridad al tablero: debe ser lo primero que se vea al iniciar
            ventanas.traerTableroAlFrente();
        }

        const int tecla = leerTecla(1);

        // ----------------------------------------------------------
        // Modo correccion (tecla C): la siguiente tecla es el valor nuevo
        // del ultimo tiro. Se atiende antes que el resto de las teclas.
        // ----------------------------------------------------------
        if (modoCorreccion) {
            int valor = -1;
            if (tecla >= '0' && tecla <= '9') valor = tecla - '0';
            else if (tecla == 't' || tecla == 'T') valor = 10;

            if (tecla == 27 || (ahoraMs() - correccionDesdeMs) > MS_CORRECCION) {
                modoCorreccion = false;
                alertaHUD = "Correccion cancelada";
                std::cout << alertaHUD << std::endl;
            } else if (valor >= 0) {
                modoCorreccion = false;
                const int jug = juego.ultimoJugador();
                const int fr = juego.ultimoFrame();
                const int idx = juego.ultimoIndice();
                std::string mensaje;
                if (juego.corregirUltimoTiro(valor, mensaje)) {
                    ultimoTiro = valor;
                    // Cache: si se corrigio un primer tiro y el frame sigue
                    // esperando el segundo, el tope pasa a lo que queda.
                    const Jugador& j = juego.jugadores()[jug];
                    if (idx == 0 && j.frameActual() == fr && j.numeroTiro() == 2) {
                        cache.pie = j.pinosEnPieEsperados();
                        cache.frame = fr;
                        cache.jugador = jug;
                    } else if (idx == 0) {
                        cache.limpiar();
                    }
                    // La vision toma el nuevo tope y olvida lo que tuviera armado.
                    seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
                    verificador.cancelar();
                    revisandoTiro = false;
                }
                alertaHUD = mensaje;
                std::cout << mensaje << std::endl;
            }
            continue;
        }

        // N (nombre de la pista) y V (camara), y lo que se teclea dentro.
        // Despues de la correccion: el valor tras C no puede abrir N ni V.
        if (atenderTeclaPista(tecla)) continue;

        // R y ESC piden confirmacion: la primera pulsacion solo avisa. Con
        // contrasena la clave ya es la confirmacion: se ejecutan directo.
        if ((tecla == 27 || tecla == 'r' || tecla == 'R') && !claveAtajos.activa()) {
            if (!confirmarTecla(tecla)) continue;
        } else if (tecla >= 0) {
            confirmacion.otraTecla();
        }

        if (tecla == 27) { salir = true; break; } // ESC (confirmado) para salir

        if (tecla == 'l' || tecla == 'L') {
            luzAzulModo = !luzAzulModo;
            std::ofstream(pista::archivo("luz_pista.txt")) << (luzAzulModo ? "azul" : "blanca") << "\n";
            // La imagen cambia (color <-> B/N): el detector de barra por
            // movimiento empieza de cero para no ver un "destello".
            detectorBarra.reiniciar();
            alertaHUD = luzAzulModo ? "LUZ AZUL"
                                    : "LUZ BLANCA";
            std::cout << alertaHUD << std::endl;
        } else if (tecla == 'p' || tecla == 'P') {
            pausaJuego = !pausaJuego;
            if (!pausaJuego) {
                // Al reanudar la vision empieza de cero con lo que espera el
                // marcador: lo que paso en la pista durante la pausa no cuenta.
                seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
                verificador.cancelar();
                revisandoTiro = false;
                alertaHUD = "Juego reanudado";
            } else {
                alertaHUD = "Juego en pausa";
            }
            std::cout << alertaHUD << std::endl;
        } else if (tecla == 'c' || tecla == 'C') {
            if (juego.hayUltimoTiro()) {
                modoCorreccion = true;
                correccionDesdeMs = ahoraMs();
                // El valor nuevo es la segunda tecla de C: pasa sin clave.
                claveAtajos.permitirSiguiente(correccionDesdeMs, MS_CORRECCION);
                const Jugador& j = juego.jugadores()[juego.ultimoJugador()];
                const int actual =
                    j.frames[juego.ultimoFrame()][juego.ultimoIndice()];
                alertaHUD = "CORRECCION: ultimo tiro de " + j.nombre + " (frame " +
                            std::to_string(juego.ultimoFrame() + 1) + ") = " +
                            std::to_string(actual) +
                            ". Teclea el valor correcto (0-9, T=10) o ESC";
            } else {
                alertaHUD = "No hay tiro para corregir";
            }
            std::cout << alertaHUD << std::endl;
        } else if (tecla == 'z' || tecla == 'Z') {
            // Repetir tiro: borra el ultimo tiro registrado (p. ej. un 0
            // fantasma) y el turno vuelve a ese jugador y tiro.
            std::string mensaje;
            if (juego.deshacerUltimoTiro(mensaje)) {
                const Jugador& j = juego.jugadorActual();
                if (j.numeroTiro() == 2) {
                    cache.pie = j.pinosEnPieEsperados();
                    cache.frame = j.frameActual();
                    cache.jugador = juego.indiceJugadorActual();
                } else {
                    cache.limpiar();
                }
                // Se quita la pausa de acomodo que abrio el tiro borrado y la
                // vision empieza de cero con el tope correcto.
                ignorarPinosHastaMs = 0;
                pausaMaquina = false;
                seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
                verificador.cancelar();
                revisandoTiro = false;
                resultadoHastaMs = 0;
                ultimoTiro = -1;
            }
            alertaHUD = mensaje;
            std::cout << mensaje << std::endl;
        } else if (tecla == 'r' || tecla == 'R') {
            // Antes de reiniciar se pregunta si es con jugadores nuevos
            // (S = configuracion de partida otra vez, N = mismos jugadores).
            preguntaReinicio = true;
            preguntaReinicioDesdeMs = ahoraMs();
        } else if (tecla == 13 || tecla == ' ') {
            if (juego.cambioTurnoPendiente()) {
                juego.confirmarCambioTurno();
                std::cout << "Cambio de tiro confirmado manualmente: "
                          << juego.jugadorActual().nombre << std::endl;
            }
        } else if (tecla == 't' || tecla == 'T') {
            std::string mensaje;
            if (registrarConCache(juego, cache, 10, true, mensaje)) {
                ultimoTiro = 10;
                alertaHUD.clear();
                mostrarResultado();
                // La vision no debe registrar este tiro otra vez.
                seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
                verificador.cancelar();
            } else {
                alertaHUD = mensaje;
            }
            std::cout << "Tiro manual (strike): " << mensaje << std::endl;
        } else if (tecla >= '0' && tecla <= '9') {
            std::string mensaje;
            if (registrarConCache(juego, cache, tecla - '0', true, mensaje)) {
                ultimoTiro = tecla - '0';
                alertaHUD.clear();
                mostrarResultado();
                // La vision no debe registrar este tiro otra vez.
                seguimiento.tiroManual(ahoraMs(), juego.pinosEnPieEsperados());
                verificador.cancelar();
            } else {
                alertaHUD = mensaje;
            }
            std::cout << "Tiro manual: " << mensaje << std::endl;
        }
    }

    if (depurarCuadros) volcarCapturaDebug("salida");

    try {
        cam.release();
    } catch (const cv::Exception& e) {
        std::cout << "Camara: " << e.what() << std::endl;
    }
    ventanas.cerrar();

#ifdef _WIN32
    if (SUCCEEDED(comIniciado)) CoUninitialize();
#endif
}

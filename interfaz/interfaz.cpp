#ifdef _WIN32
#define NOMINMAX
#endif

#include "interfaz/interfaz.h"

#include "configuracion.h"
#include "interfaz/pista.h"
#include "interfaz/tablero.h"
#include "interfaz/texto.h"

#include <algorithm>
#include <cmath>
#include <iostream>

#ifdef _WIN32
#include <Windows.h>
#pragma comment(lib, "user32.lib")
#endif

namespace {

constexpr int MAX_LETRAS_NOMBRE = 10;

// La ventana de la camara vive siempre al fondo (detras del tablero, la
// configuracion y cualquier otra ventana). Si alguien la activa con un clic,
// vuelve al fondo en el siguiente refresco.
#ifdef _WIN32
HWND ventanaPorTitulo(const std::string& titulo) {
    return FindWindowW(nullptr, pista::ancho(titulo).c_str());
}

// La ventana activa es de este proceso (esta pista).
bool focoEnEsteProceso() {
    HWND f = GetForegroundWindow();
    if (!f) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    return pid == GetCurrentProcessId();
}
#endif

// Pasa el teclado a la pista n: a su configuracion si esta abierta, si no
// a su tablero. false si esa pista no esta abierta.
bool activarPista(int n) {
    if (!pista::varias()) return false;
#ifdef _WIN32
    HWND tab = ventanaPorTitulo(pista::tituloDe("Tablero", n));
    HWND cfg = ventanaPorTitulo(pista::tituloDe("Configuracion", n));
    HWND destino = cfg ? cfg : tab;
    if (!destino) return false;
    if (IsIconic(destino)) ShowWindow(destino, SW_RESTORE);
    // Somos la ventana activa: Windows nos deja pasar el foco a otro proceso.
    AllowSetForegroundWindow(ASFW_ANY);
    SetForegroundWindow(destino);
    return true;
#else
    (void)n;
    return false;
#endif
}

// Icono del programa (recursos/boliche.rc, id 1) en la barra de titulo y la
// barra de tareas de una ventana de OpenCV.
void ponerIcono(const std::string& titulo) {
#ifdef _WIN32
    HWND h = ventanaPorTitulo(titulo);
    if (!h) return;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    HICON grande = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                     GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    HICON chico = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                    GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (grande) SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)grande);
    if (chico) SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)chico);
#else
    (void)titulo;
#endif
}

void camaraAlFondo() {
#ifdef _WIN32
    HWND h = ventanaPorTitulo(pista::titulo("Camara"));
    if (h)
        SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
}

// Ventana de configuracion enlazada al tablero mientras esta abierta: queda
// como ventana "hija" del tablero (siempre encima de el), el tablero no
// acepta clics y la configuracion recupera el foco si lo pierde.
struct EnlaceConfiguracion {
#ifdef _WIN32
    HWND cfg = nullptr;
    HWND tab = nullptr;
    EnlaceConfiguracion() {
        cfg = ventanaPorTitulo(pista::titulo("Configuracion"));
        tab = ventanaPorTitulo(pista::titulo("Tablero"));
        if (cfg && tab) {
            SetWindowLongPtrW(cfg, GWLP_HWNDPARENT, (LONG_PTR)tab);
            EnableWindow(tab, FALSE);
        }
        // Con 2 pistas las dos configuraciones salen a la vez, cada una en
        // su mitad; al arrancar el teclado lo tiene la Pista 1 (TAB cambia).
        if (cfg && (!pista::varias() || pista::numero() == 1 || focoEnEsteProceso()))
            SetForegroundWindow(cfg);
        mantener();
    }
    // Llamar en cada vuelta del ciclo de configuracion.
    void mantener() const {
        if (!cfg) return;
        SetWindowPos(cfg, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        // Con 2 pistas solo recupera el foco dentro de su propia pista: si el
        // operador paso a la otra pista (TAB o clic), no se lo quita.
        if (GetForegroundWindow() != cfg && (!pista::varias() || focoEnEsteProceso()))
            SetForegroundWindow(cfg);
    }
    ~EnlaceConfiguracion() {
        if (tab) EnableWindow(tab, TRUE);
        if (cfg) SetWindowPos(cfg, HWND_NOTOPMOST, 0, 0, 0, 0,
                              SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
#else
    void mantener() const {}
#endif
};

// Letra aceptada en un nombre (solo A-Z / a-z), o 0 si no es una letra.
char letraDeNombre(int tecla) {
    if ((tecla >= 'a' && tecla <= 'z') || (tecla >= 'A' && tecla <= 'Z')) return (char)tecla;
    return 0;
}

constexpr int ANCHO_CAMARA = 1280;
constexpr int ALTO_CAMARA = 960;
constexpr int ANCHO_CONFIG = 900;
constexpr int ALTO_CONFIG = 300;

// Realce solo para la ventana de la camara. La pista se ilumina en azul y el
// fondo queda casi negro. Un unico LUT por canal aclara las sombras y, como el
// canal azul se levanta menos que el verde/rojo, neutraliza el tinte sin lavar
// la imagen. Cuesta ~1 ms por cuadro y no toca la imagen que va al detector.
void realzarVistaAzul(cv::Mat& bgr) {
    if (bgr.empty() || bgr.channels() != 3) return;

    static const cv::Mat lutAzul = [] {
        cv::Mat lut(1, 256, CV_8UC3);
        for (int i = 0; i < 256; ++i) {
            const double v = i / 255.0;
            lut.at<cv::Vec3b>(0, i) = cv::Vec3b(
                cv::saturate_cast<uchar>(std::pow(v, 0.75) * 255.0),  // B
                cv::saturate_cast<uchar>(std::pow(v, 0.65) * 255.0),  // G
                cv::saturate_cast<uchar>(std::pow(v, 0.65) * 255.0)); // R
        }
        return lut;
    }();

    cv::LUT(bgr, lutAzul, bgr);
}

#ifdef _WIN32
struct InfoMonitor {
    cv::Rect rect;       // area completa del monitor (para el fullscreen)
    cv::Rect trabajo;    // area util (sin barra de tareas)
    bool primario = false;
};

std::vector<InfoMonitor> enumerarMonitores() {
    std::vector<InfoMonitor> monitores;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR hMon, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFO mi{};
            mi.cbSize = sizeof(MONITORINFO);
            if (GetMonitorInfoW(hMon, &mi)) {
                auto* v = reinterpret_cast<std::vector<InfoMonitor>*>(lp);
                InfoMonitor m;
                m.rect = cv::Rect(mi.rcMonitor.left, mi.rcMonitor.top,
                                  mi.rcMonitor.right - mi.rcMonitor.left,
                                  mi.rcMonitor.bottom - mi.rcMonitor.top);
                m.trabajo = cv::Rect(mi.rcWork.left, mi.rcWork.top,
                                     mi.rcWork.right - mi.rcWork.left,
                                     mi.rcWork.bottom - mi.rcWork.top);
                m.primario = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                v->push_back(m);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&monitores));
    return monitores;
}
#endif

} // namespace

RepartoPantallas repartirPantallas() {
#ifdef _WIN32
    // Fullscreen nitido: trabajamos en pixeles reales de la pantalla (sin
    // que Windows escale la ventana por el aumento de DPI del 125%).
    SetProcessDPIAware();
#endif

    RepartoPantallas reparto;
    reparto.monitorTablero = cv::Rect(0, 0, 1920, 1080);
    reparto.monitorCamara = reparto.monitorTablero;

#ifdef _WIN32
    reparto.monitorTablero =
        cv::Rect(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    reparto.monitorCamara = reparto.monitorTablero;

    const std::vector<InfoMonitor> monitores = enumerarMonitores();
    for (const auto& m : monitores) {
        if (m.primario) reparto.monitorCamara = m.trabajo;
    }
    for (const auto& m : monitores) {
        if (!m.primario) {
            reparto.monitorTablero = m.rect;
            reparto.tableroEnSecundario = true;
            break;
        }
    }
    if (!monitores.empty() && !reparto.tableroEnSecundario) {
        reparto.monitorTablero = monitores[0].rect;   // un solo monitor
    }
#endif

    if (reparto.monitorTablero.width < 800 || reparto.monitorTablero.height < 600) {
        reparto.monitorTablero = cv::Rect(0, 0, 1920, 1080);
    }
    if (reparto.monitorCamara.width < 640 || reparto.monitorCamara.height < 480) {
        reparto.monitorCamara = cv::Rect(0, 0, 1536, 864);
    }

    // Dos pistas: cada tablero en su mitad del area util (sin la barra de
    // tareas) del monitor del tablero; cada camara en su mitad, al fondo.
    if (pista::varias()) {
        // Sin bordes: el monitor completo (tapa la barra de tareas). Con
        // bordes: el area util (sin la barra de tareas).
        cv::Rect util = reparto.monitorTablero;
#ifdef _WIN32
        if (!DOS_PISTAS_SIN_BORDES)
            for (const auto& m : enumerarMonitores())
                if (m.rect == reparto.monitorTablero) util = m.trabajo;
#endif
        reparto.zonaPista = mitadPantalla(util, pista::numero());
        reparto.zonaCamara = mitadPantalla(reparto.monitorCamara, pista::numero());
    }
    return reparto;
}

cv::Rect mitadPantalla(const cv::Rect& r, int n) {
    const int mitad = r.width / 2;
    return n <= 1 ? cv::Rect(r.x, r.y, mitad, r.height)
                  : cv::Rect(r.x + mitad, r.y, r.width - mitad, r.height);
}

std::vector<std::string> pedirConfiguracionInterfaz(const cv::Rect& monitor) {
    const std::string VENTANA_CFG = pista::titulo("Configuracion");

    // Mismos colores que el marcador (marcador.cpp)
    const cv::Scalar FONDO(120, 24, 24);
    const cv::Scalar CABECERA(220, 52, 52);
    const cv::Scalar CAJA(90, 20, 20);
    const cv::Scalar CAJA_BORDE(220, 130, 130);
    const cv::Scalar MARCO(240, 150, 150);
    const cv::Scalar TEXTO(255, 255, 255);
    const cv::Scalar TEXTO_SUAVE(255, 200, 200);
    const cv::Scalar ACENTO(0, 251, 161);
    const cv::Scalar AVISO(224, 60, 60);

    cv::namedWindow(VENTANA_CFG, cv::WINDOW_NORMAL);
    // Centrada sobre el tablero (con 2 pistas, sobre la mitad de esta
    // pista); si la mitad es angosta la ventana se achica proporcional.
    const int anchoVentana = std::max(320, std::min(ANCHO_CONFIG, monitor.width - 24));
    const int altoVentana = ALTO_CONFIG * anchoVentana / ANCHO_CONFIG;
    cv::resizeWindow(VENTANA_CFG, anchoVentana, altoVentana);
    cv::moveWindow(VENTANA_CFG, monitor.x + (monitor.width - anchoVentana) / 2,
                   monitor.y + (monitor.height - altoVentana) / 2);
    // Enlazada al tablero y con prioridad mientras este abierta; la camara
    // se queda al fondo.
    ponerIcono(VENTANA_CFG);
    camaraAlFondo();
    const EnlaceConfiguracion enlace;

    std::vector<std::string> nombres;
    std::string texto, error, nombreTemporal;
    int paso = 0;             // 0 = cantidad de jugadores, 1..N = nombre del jugador
    int cantidad = JUGADORES_POR_DEFECTO;
    bool confirmando = false; // el nombre escrito esta esperando confirmacion

    while (true) {
        cv::Mat lienzo(ALTO_CONFIG, ANCHO_CONFIG, CV_8UC3, FONDO);

        // Marco exterior y cabecera, como el marcador
        cv::rectangle(lienzo, cv::Rect(2, 2, ANCHO_CONFIG - 4, ALTO_CONFIG - 4), MARCO, 2);
        cv::rectangle(lienzo, cv::Rect(20, 20, ANCHO_CONFIG - 40, 48), CABECERA, cv::FILLED);
        const std::string tituloCfg =
            pista::varias() ? "CONFIGURACION DE LA PARTIDA - " + pista::leerNombre()
                            : std::string("CONFIGURACION DE LA PARTIDA");
        cv::putText(lienzo, tituloCfg, cv::Point(36, 52),
                    cv::FONT_HERSHEY_SIMPLEX, 0.62, TEXTO, 1, cv::LINE_AA);

        std::string pregunta;
        std::string contenido;
        std::string ayuda = "ENTER: confirmar    BACKSPACE: borrar    ESC: cancelar";
        if (paso > 0 && !confirmando)
            ayuda = "Solo letras, maximo " + std::to_string(MAX_LETRAS_NOMBRE) +
                    "    ENTER: confirmar    ESC: cancelar";

        if (paso == 0) {
            pregunta = "Cantidad de jugadores? (" + std::to_string(MIN_JUGADORES) +
                       " - " + std::to_string(MAX_JUGADORES) + ")";
            contenido = texto + "|";
        } else if (!confirmando) {
            pregunta = "Nombre del jugador " + std::to_string(paso) + ":";
            contenido = texto + "|";
        } else {
            pregunta = "Confirme el nombre del jugador " + std::to_string(paso) + ":";
            contenido = nombreTemporal;
            ayuda = "ENTER: confirmar el nombre    B: escribir otro nombre";
        }

        cv::putText(lienzo, pregunta, cv::Point(40, 120), cv::FONT_HERSHEY_SIMPLEX, 0.85,
                    TEXTO, 2, cv::LINE_AA);

        // Caja de texto
        cv::rectangle(lienzo, cv::Rect(38, 145, ANCHO_CONFIG - 76, 58), CAJA, cv::FILLED);
        cv::rectangle(lienzo, cv::Rect(38, 145, ANCHO_CONFIG - 76, 58), CAJA_BORDE, 2);
        ponerTexto(lienzo, contenido, cv::Point(54, 185), cv::FONT_HERSHEY_SIMPLEX, 0.9,
                   ACENTO, 2);

        if (!error.empty()) {
            cv::putText(lienzo, error, cv::Point(40, 238), cv::FONT_HERSHEY_SIMPLEX, 0.7,
                        AVISO, 2, cv::LINE_AA);
        }
        cv::putText(lienzo, ayuda, cv::Point(40, 272), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                    TEXTO_SUAVE, 1, cv::LINE_AA);

        cv::imshow(VENTANA_CFG, lienzo);
        enlace.mantener();

        int tecla = cv::waitKey(30);
        // TAB: el teclado pasa a la otra pista (su configuracion o su tablero).
        if (tecla == 9) {
            activarPista(pista::otra());
            continue;
        }
        if (tecla == 27) {                    // ESC: cancelar
            cv::destroyWindow(VENTANA_CFG);
            std::cout << "Configuracion cancelada: " << JUGADORES_POR_DEFECTO
                      << " jugadores por defecto." << std::endl;
            std::vector<std::string> porDefecto;
            for (int i = 1; i <= JUGADORES_POR_DEFECTO; ++i)
                porDefecto.push_back("Jugador " + std::to_string(i));
            return porDefecto;
        }

        if (confirmando) {
            // Solo se acepta la confirmacion o volver a escribir el nombre
            if (tecla == 13 || tecla == 10 || tecla == 's' || tecla == 'S') {
                nombres.push_back(nombreTemporal);
                if ((int)nombres.size() >= cantidad) break;
                paso++;
                confirmando = false;
                nombreTemporal.clear();
                texto.clear();
                error.clear();
            } else if (tecla == 'b' || tecla == 'B' || tecla == 8 || tecla == 127) {
                confirmando = false;
                texto = nombreTemporal;      // se edita el nombre anterior
                nombreTemporal.clear();
                error.clear();
            }
            continue;
        }

        if (tecla == 8 || tecla == 127) {     // BACKSPACE
            if (!texto.empty()) texto.pop_back();
            continue;
        }
        if (tecla == 13 || tecla == 10) {     // ENTER
            if (paso == 0) {
                int n = 0;
                try {
                    n = std::stoi(texto);
                } catch (const std::exception&) {
                    n = 0;
                }
                if (n < MIN_JUGADORES || n > MAX_JUGADORES) {
                    error = "La cantidad debe ser un numero entre " +
                            std::to_string(MIN_JUGADORES) + " y " +
                            std::to_string(MAX_JUGADORES) + ".";
                    continue;
                }
                cantidad = n;
                paso = 1;
                texto.clear();
                error.clear();
            } else {
                if (texto.empty()) {
                    error = "El nombre no puede estar vacio.";
                    continue;
                }
                // Se pide confirmar el nombre antes de tomarlo
                nombreTemporal = texto;
                texto.clear();
                confirmando = true;
                error.clear();
            }
            continue;
        }
        if (tecla < 0) continue;
        if (paso == 0) {
            // Cantidad de jugadores: solo digitos.
            if (tecla >= '0' && tecla <= '9' && texto.size() < 2) {
                texto += (char)tecla;
                error.clear();
            }
            continue;
        }
        // Nombre: solo letras A-Z, a-z y la ñ / Ñ, maximo MAX_LETRAS_NOMBRE.
        const char letra = letraDeNombre(tecla);
        if (letra == 0) {
            error = "Solo se permiten letras (A-Z), sin espacios ni numeros.";
            continue;
        }
        if ((int)texto.size() >= MAX_LETRAS_NOMBRE) {
            error = "Maximo " + std::to_string(MAX_LETRAS_NOMBRE) + " letras por nombre.";
            continue;
        }
        texto += letra;
        error.clear();
    }

    cv::destroyWindow(VENTANA_CFG);
    std::cout << "Partida para " << cantidad << " jugadores." << std::endl;
    return nombres;
}

void VentanasJuego::crear(const RepartoPantallas& reparto) {
    const bool dosPistas = pista::varias() && !reparto.zonaPista.empty();
    const cv::Rect zonaTab = dosPistas ? reparto.zonaPista : reparto.monitorTablero;
    anchoTab_ = zonaTab.width;
    altoTab_ = zonaTab.height;
    ventanaTablero_ = pista::titulo("Tablero");
    ventanaCamara_ = pista::titulo("Camara");

    // Tablero a pantalla completa en el monitor elegido. Primero lo movemos a
    // ese monitor para que OpenCV aplique el fullscreen sobre el correcto.
    cv::namedWindow(ventanaTablero_, cv::WINDOW_NORMAL);
    cv::moveWindow(ventanaTablero_, zonaTab.x, zonaTab.y);
    cv::resizeWindow(ventanaTablero_, anchoTab_, altoTab_);
    if (dosPistas) {
#ifdef _WIN32
        // Media pantalla: la ventana ocupa exactamente su mitad; el dibujo se
        // hace al tamano del area interior. Sin bordes (DOS_PISTAS_SIN_BORDES)
        // se quitan barra de titulo y marco y la ventana queda "siempre
        // encima" para tapar la barra de tareas, como un fullscreen a medias.
        HWND hTab = ventanaPorTitulo(ventanaTablero_);
        if (hTab) {
            ShowWindow(hTab, SW_RESTORE);
            HWND orden = HWND_TOP;
            UINT banderas = SWP_SHOWWINDOW | SWP_NOACTIVATE;
            if (DOS_PISTAS_SIN_BORDES) {
                LONG_PTR estilo = GetWindowLongPtrW(hTab, GWL_STYLE);
                estilo &= ~(LONG_PTR)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU |
                                      WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_BORDER |
                                      WS_DLGFRAME);
                estilo |= WS_POPUP;
                SetWindowLongPtrW(hTab, GWL_STYLE, estilo);
                LONG_PTR ext = GetWindowLongPtrW(hTab, GWL_EXSTYLE);
                ext &= ~(LONG_PTR)(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME);
                SetWindowLongPtrW(hTab, GWL_EXSTYLE, ext);
                orden = HWND_TOPMOST;
                banderas |= SWP_FRAMECHANGED;
            }
            SetWindowPos(hTab, orden, zonaTab.x, zonaTab.y, zonaTab.width, zonaTab.height,
                         banderas);
            RECT cr{};
            if (GetClientRect(hTab, &cr) && cr.right > 200 && cr.bottom > 200) {
                anchoTab_ = cr.right;
                altoTab_ = cr.bottom;
            }
        }
#endif
    } else if (TABLERO_FULLSCREEN) {
        try {
            cv::setWindowProperty(ventanaTablero_, cv::WND_PROP_FULLSCREEN,
                                  cv::WINDOW_FULLSCREEN);
        } catch (const cv::Exception& e) {
            std::cout << "No se pudo activar pantalla completa: " << e.what() << std::endl;
        }
    } else {
#ifdef _WIN32
        // Pantalla completa en modo ventana: ventana normal (con barra de
        // titulo) maximizada en el monitor del tablero.
        HWND hTab = ventanaPorTitulo(ventanaTablero_);
        if (hTab) ShowWindow(hTab, SW_MAXIMIZE);
#endif
    }

    lienzoTab_ = cv::Mat(altoTab_, anchoTab_, CV_8UC3, cv::Scalar(120, 24, 24));

    // Logo del encabezado (se copia junto al ejecutable al compilar).
    logo_ = cv::imread("logo.png", cv::IMREAD_UNCHANGED);
    if (logo_.empty()) std::cout << "Aviso: no se encontro logo.png (encabezado sin logo)" << std::endl;

    // Camara: ventana normal en el monitor principal (con 2 pistas, en la
    // mitad de esta pista). Vive al fondo, detras de los tableros.
    const cv::Rect zonaCam = dosPistas ? reparto.zonaCamara : reparto.monitorCamara;
    const int ventanaCamW = std::min(ANCHO_CAMARA, std::max(320, zonaCam.width - 40));
    const int ventanaCamH = std::min(ALTO_CAMARA, std::max(240, zonaCam.height - 40));
    cv::namedWindow(ventanaCamara_, cv::WINDOW_NORMAL);
    cv::resizeWindow(ventanaCamara_, ventanaCamW, ventanaCamH);
    cv::moveWindow(ventanaCamara_, zonaCam.x + 24, zonaCam.y + 48);

    lienzoCam_ = cv::Mat(ALTO_CAMARA, ANCHO_CAMARA, CV_8UC3, cv::Scalar(18, 18, 22));
    ponerIcono(ventanaTablero_);
    ponerIcono(ventanaCamara_);
    camaraAlFondo();
    ajustarEscala(JUGADORES_POR_DEFECTO);
}

void VentanasJuego::ajustarEscala(int filasMarcador) {
    // Con 1-3 jugadores el marcador clasico conserva el tamano de 4 filas.
    filasMarcador_ = std::max(JUGADORES_POR_DEFECTO, filasMarcador);

    // El marcador se escala para que quepa completo segun la cantidad de
    // jugadores (una fila por jugador) y quede centrado en la pantalla.
    const double anchoBaseMarcador = 1040.0;
    const double altoBaseMarcador = 121.0 + 86.0 * filasMarcador_;
    escalaTablero_ = (anchoTab_ - 32.0) / anchoBaseMarcador;
    // Se reserva abajo la franja de la banda de avisos (ESPERE, TU TURNO...)
    // para que nunca tape el marcador.
    const double escalaPorAlto =
        (altoTab_ - altoBandaAviso(altoTab_) - 32.0) / altoBaseMarcador;
    if (escalaPorAlto < escalaTablero_) escalaTablero_ = escalaPorAlto;
    if (escalaTablero_ <= 0.0) escalaTablero_ = 1.0;
}

int altoBandaAviso(int altoImagen) { return std::max(40, altoImagen / 11); }

void dibujarAviso(cv::Mat& img, const AvisoPista& aviso, bool permitirGrande) {
    if (img.empty() || aviso.estado == AvisoPista::NINGUNO || aviso.texto.empty()) return;

    cv::Scalar color;
    switch (aviso.estado) {
        case AvisoPista::ESPERE: color = cv::Scalar(30, 30, 200); break;          // rojo
        case AvisoPista::TU_TURNO: color = cv::Scalar(40, 170, 40); break;        // verde
        case AvisoPista::TIRO_EN_CURSO: color = cv::Scalar(190, 110, 20); break;  // azul
        case AvisoPista::REVISANDO: color = cv::Scalar(0, 120, 230); break;       // naranja
        case AvisoPista::STRIKE: color = cv::Scalar(0, 165, 215); break;          // dorado
        case AvisoPista::SPARE: color = cv::Scalar(40, 170, 40); break;           // verde
        case AvisoPista::RESULTADO: color = cv::Scalar(190, 110, 20); break;      // azul
        case AvisoPista::CONFIRMAR: color = cv::Scalar(140, 40, 140); break;      // morado
        default: return;
    }
    const bool grande = permitirGrande && aviso.grande;
    const int W = img.cols, H = img.rows;
    const int banda = altoBandaAviso(H);
    cv::Rect caja = grande ? cv::Rect(W / 10, (int)(H * 0.36), W * 8 / 10, (int)(H * 0.24))
                           : cv::Rect(0, H - banda, W, banda);
    caja &= cv::Rect(0, 0, W, H);
    if (caja.width <= 0 || caja.height <= 0) return;

    // Fondo semitransparente para no tapar del todo los puntajes.
    cv::Mat zona = img(caja);
    cv::Mat fondo(zona.size(), zona.type(), color);
    cv::addWeighted(fondo, grande ? 0.88 : 0.80, zona, grande ? 0.12 : 0.20, 0.0, zona);
    if (grande) cv::rectangle(img, caja, cv::Scalar(255, 255, 255), std::max(2, H / 180));

    // Texto lo mas grande posible dentro de la caja.
    const int fuente = cv::FONT_HERSHEY_DUPLEX;
    int base = 0;
    const cv::Size t1 = medirTexto(aviso.texto, fuente, 1.0, 2, &base);
    double escala = std::min(caja.width * 0.90 / std::max(1, t1.width),
                             caja.height * (grande ? 0.40 : 0.55) / std::max(1, t1.height));
    escala = std::max(0.4, escala);
    const int grosor = std::max(2, (int)std::lround(escala * 1.3));
    const cv::Size t = medirTexto(aviso.texto, fuente, escala, grosor, &base);
    const cv::Point pos(caja.x + (caja.width - t.width) / 2,
                        caja.y + (caja.height + t.height) / 2);
    ponerTexto(img, aviso.texto, pos + cv::Point(grosor, grosor), fuente, escala,
               cv::Scalar(0, 0, 0), grosor);
    ponerTexto(img, aviso.texto, pos, fuente, escala, cv::Scalar(255, 255, 255), grosor);
}

void VentanasJuego::mostrarTablero(const BowlingGame& juego, const DatosTablero& datos) {
    if (lienzoTab_.empty()) return;
    dibujarTablero(lienzoTab_, juego, datos, logo_);
    // Los avisos grandes (TU TURNO al inicio, STRIKE / SPARE / N PINOS) van
    // encima, al centro; los demas ya estan en la franja bajo el encabezado.
    if (datos.aviso.grande) dibujarAviso(lienzoTab_, datos.aviso, true);
    cv::imshow(ventanaTablero_, lienzoTab_);
}

void VentanasJuego::mostrarTablero(const BowlingGame& juego, int pinosEnPie, int ultimoTiro,
                                   const AvisoPista& aviso, bool revisando) {
    DatosTablero datos;
    datos.aviso = aviso;
    datos.revisando = revisando;
    datos.pinosEnPie = pinosEnPie;
    datos.ultimoTiro = ultimoTiro;
    mostrarTablero(juego, datos);
}

void VentanasJuego::mostrarTableroAnterior(const BowlingGame& juego, int pinosEnPie,
                                           int ultimoTiro, const AvisoPista& aviso,
                                           bool revisando) {
    lienzoTab_.setTo(cv::Scalar(120, 24, 24));

    cv::Mat tablero = dibujarMarcador(juego, pinosEnPie, ultimoTiro, escalaTablero_, revisando);
    const int xTablero = (anchoTab_ - tablero.cols) / 2;
    // Centrado en el espacio libre sobre la banda de avisos.
    const int altoLibre = altoTab_ - altoBandaAviso(altoTab_);
    const int yTablero = std::max(0, (altoLibre - tablero.rows) / 2);
    if (xTablero >= 0 && yTablero >= 0 && xTablero + tablero.cols <= anchoTab_ &&
        yTablero + tablero.rows <= altoTab_) {
        tablero.copyTo(lienzoTab_(cv::Rect(xTablero, yTablero, tablero.cols, tablero.rows)));
    }
    dibujarAviso(lienzoTab_, aviso, true);
    cv::imshow(ventanaTablero_, lienzoTab_);
}

void VentanasJuego::mostrarCamara(const cv::Mat& frame,
                                  const std::vector<Deteccion>& detecciones,
                                  const std::vector<ValidadorPinos::Pino>& pinos,
                                  const cv::Rect& barraDetectada,
                                  const BowlingGame& juego,
                                  const EstadoVista& estado,
                                  const std::string& dispositivo) {
    if (frame.empty()) return;

    const double escVista = std::min(ANCHO_CAMARA / (double)frame.cols,
                                     ALTO_CAMARA / (double)frame.rows);
    const int anchoVista = std::max(1, (int)std::lround(frame.cols * escVista));
    const int altoVista = std::max(1, (int)std::lround(frame.rows * escVista));
    const int dxVista = (ANCHO_CAMARA - anchoVista) / 2;
    const int dyVista = (ALTO_CAMARA - altoVista) / 2;

    lienzoCam_.setTo(cv::Scalar(18, 18, 22));
    cv::resize(frame, vistaCam_, cv::Size(anchoVista, altoVista));

    // La correccion de luz azul del detector es estricta y casi nunca se
    // activa con el tinte suave de la pista. Para la vista basta con que el
    // azul domine ligeramente: el realce es inocuo y evita ver el fondo negro.
    const cv::Scalar medias = cv::mean(vistaCam_);
    const double azulB = medias[0], azulG = medias[1], azulR = medias[2];
    const bool tinteAzul = (azulB > azulG) && (azulB > azulR) &&
                           (azulB - (azulG + azulR) * 0.5 > 3.0);
    const bool realceVista = estado.luzAzul || tinteAzul;
    if (realceVista) realzarVistaAzul(vistaCam_);

    vistaCam_.copyTo(lienzoCam_(cv::Rect(dxVista, dyVista, anchoVista, altoVista)));

    const float sx = anchoVista / (float)frame.cols;
    const float sy = altoVista / (float)frame.rows;
    const double fEtiqueta = 0.7 * (anchoVista / 1024.0);
    const double fEtiquetaValidando = 0.6 * (anchoVista / 1024.0);

    // Estado en una franja oscura arriba (deja libres los pinos de abajo)
    const Jugador& actual = juego.jugadorActual();
    std::string infoTurno = "Turno: " + actual.nombre;
    if (actual.frameActual() >= 0) {
        infoTurno += "   Frame " + std::to_string(actual.frameActual() + 1) +
                     "   Tiro " + std::to_string(actual.numeroTiro());
    }
    std::string infoPinos = "Pinos en pie: " + std::to_string(estado.pinosEnPie) +
                            "/10   validando: " + std::to_string(estado.validando) +
                            "   (esperados: " +
                            (estado.esperados >= 0 ? std::to_string(estado.esperados) : "-") +
                            ")";
    std::string infoTiro = "Ultimo tiro: " +
                           (estado.ultimoTiro >= 0
                                ? std::to_string(estado.ultimoTiro) + " pinos caidos"
                                : "-");
    if (!estado.camaraBN)
        infoTiro += "   | franjas: " + std::to_string(estado.cuellos.size()) + " cuellos, " +
                    std::to_string(estado.cuellosConfirmados) + " con IA, +" +
                    std::to_string(estado.cajasFranja.size());
    std::string infoIA = "IA: " + std::to_string(estado.msIA) + " ms (" +
                         std::to_string((int)(1000.0 / std::max(0.01, estado.msIA))) +
                         " FPS) | " + dispositivo;
    infoIA += estado.camaraBN ? " | LUZ BLANCA" : " | LUZ AZUL";
    if (realceVista) infoIA += " | luz azul: vista realzada";

    cv::Rect franja(0, 0, ANCHO_CAMARA, estado.alerta.empty() ? 304 : 348);
    cv::Mat zona = lienzoCam_(franja);
    cv::Mat oscuro(zona.size(), CV_8UC3, cv::Scalar(8, 10, 14));
    cv::addWeighted(oscuro, 0.62, zona, 0.38, 0, zona);

    const int xTexto = 24, yTexto = 40, dyLinea = 44;
    cv::putText(lienzoCam_, infoIA, cv::Point(xTexto, yTexto), cv::FONT_HERSHEY_SIMPLEX,
                0.75, cv::Scalar(170, 170, 190), 2);
    ponerTexto(lienzoCam_, infoTurno, cv::Point(xTexto, yTexto + dyLinea),
               cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(255, 255, 255), 2);
    cv::putText(lienzoCam_, infoPinos, cv::Point(xTexto, yTexto + 2 * dyLinea),
                cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 255, 255), 2);
    cv::putText(lienzoCam_, infoTiro, cv::Point(xTexto, yTexto + 3 * dyLinea),
                cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 255, 0), 2);

    bool escrito = false;
    if (estado.pausaMaquina) {
        cv::putText(lienzoCam_, "Pausa de acomodo (14 s): la maquina recoloca los pinos",
                    cv::Point(xTexto, yTexto + 4 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(0, 200, 255), 2);
        escrito = true;
    } else if (estado.cambioPendiente) {
        cv::putText(lienzoCam_, "Cambio de tiro pendiente: esperando la barra",
                    cv::Point(xTexto, yTexto + 4 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(0, 160, 255), 2);
        escrito = true;
    } else if (estado.puntosRegistrados) {
        cv::putText(lienzoCam_, "Puntos registrados: la barra confirma el cambio de tiro",
                    cv::Point(xTexto, yTexto + 4 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(0, 255, 120), 2);
        escrito = true;
    } else if (estado.tiroEnCurso) {
        // Los puntos se registran solos al caer los pinos; la barra solo
        // confirma el cambio de tiro.
        cv::putText(lienzoCam_, "Tiro en curso: los puntos se registran al caer los pinos",
                    cv::Point(xTexto, yTexto + 4 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(255, 160, 0), 2);
        escrito = true;
    }
    if (!escrito) {
        cv::putText(lienzoCam_, "Esperando bola o caida de pinos",
                    cv::Point(xTexto, yTexto + 4 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(140, 140, 150), 2);
    }
    if (!estado.alerta.empty()) {
        cv::putText(lienzoCam_, estado.alerta, cv::Point(xTexto, yTexto + 6 * dyLinea),
                    cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(60, 60, 255), 2);
    }
    if (estado.hayBarra) {
        cv::putText(lienzoCam_, "BARRA DETECTADA: cambio de tiro",
                    cv::Point(xTexto, yTexto + 5 * dyLinea), cv::FONT_HERSHEY_SIMPLEX,
                    0.8, cv::Scalar(0, 0, 255), 2);
    }

    // Luz azul: cuellos (pares de franjas rojas) en amarillo fino y pinos
    // agregados por franjas en naranja, para ver en pista que encuentra.
    auto aVista = [&](const cv::Rect& r) {
        return cv::Rect((int)(r.x * sx) + dxVista, (int)(r.y * sy) + dyVista,
                        (int)(r.width * sx), (int)(r.height * sy));
    };
    for (const cv::Rect& c : estado.cuellos)
        cv::rectangle(lienzoCam_, aVista(c), cv::Scalar(0, 255, 255), 1);
    for (const cv::Rect& c : estado.cajasFranja) {
        const cv::Rect v = aVista(c);
        cv::rectangle(lienzoCam_, v, cv::Scalar(0, 140, 255), 2);
        cv::putText(lienzoCam_, "Franja", cv::Point(v.x, v.y + v.height + 22),
                    cv::FONT_HERSHEY_SIMPLEX, fEtiquetaValidando, cv::Scalar(0, 140, 255), 2);
    }

    for (const Deteccion& d : detecciones) {
        if (d.clase == 1) continue;   // los pinos se dibujan segun su validacion
        cv::Rect box((int)(d.box.x * sx) + dxVista, (int)(d.box.y * sy) + dyVista,
                     (int)(d.box.width * sx), (int)(d.box.height * sy));
        cv::Scalar color;
        std::string nombre;
        if (d.clase == 0) {
            color = cv::Scalar(255, 0, 0);          // Azul
            nombre = "Bola";
        } else {
            color = cv::Scalar(0, 0, 255);          // Rojo
            nombre = "Barra Barredora";
        }
        cv::rectangle(lienzoCam_, box, color, 3);
        std::string label = nombre + ": " + std::to_string(int(d.confianza * 100)) + "%";
        cv::putText(lienzoCam_, label, cv::Point(box.x, std::max(24, box.y - 8)),
                    cv::FONT_HERSHEY_SIMPLEX, fEtiqueta, color, 2);
    }

    // Barra vista por color (la IA no la reconoce): se dibuja en rojo
    if (!barraDetectada.empty()) {
        cv::Rect box((int)(barraDetectada.x * sx) + dxVista,
                     (int)(barraDetectada.y * sy) + dyVista,
                     (int)(barraDetectada.width * sx),
                     (int)(barraDetectada.height * sy));
        cv::rectangle(lienzoCam_, box, cv::Scalar(0, 0, 255), 3);
        const std::string etiquetaBarra = estado.camaraBN ? "Barra Barredora (B/N)"
                                                             : "Barra Barredora (color)";
        cv::putText(lienzoCam_, etiquetaBarra,
                    cv::Point(box.x, std::max(24, box.y - 8)),
                    cv::FONT_HERSHEY_SIMPLEX, fEtiqueta, cv::Scalar(0, 0, 255), 2);
    }

    // Pinos: verde = validado (0.5 s), amarillo = en validacion con su progreso
    for (const ValidadorPinos::Pino& p : pinos) {
        cv::Rect box((int)(p.box.x * sx) + dxVista, (int)(p.box.y * sy) + dyVista,
                     (int)(p.box.width * sx), (int)(p.box.height * sy));
        if (p.confirmado) {
            cv::rectangle(lienzoCam_, box, cv::Scalar(0, 255, 0), 3);
            cv::putText(lienzoCam_, "Pino", cv::Point(box.x, std::max(24, box.y - 8)),
                        cv::FONT_HERSHEY_SIMPLEX, fEtiqueta, cv::Scalar(0, 255, 0), 2);
        } else {
            cv::rectangle(lienzoCam_, box, cv::Scalar(0, 255, 255), 2);
            int pct = (int)(p.progreso * 100);
            cv::putText(lienzoCam_, "Validando " + std::to_string(pct) + "%",
                        cv::Point(box.x, std::max(24, box.y - 8)),
                        cv::FONT_HERSHEY_SIMPLEX, fEtiquetaValidando,
                        cv::Scalar(0, 255, 255), 2);
            // Barra de progreso debajo de la caja
            cv::Rect fondo(box.x, box.y + box.height + 4, box.width, 6);
            cv::rectangle(lienzoCam_, fondo, cv::Scalar(80, 80, 80), cv::FILLED);
            cv::Rect lleno(fondo.x, fondo.y, (int)(fondo.width * p.progreso), fondo.height);
            cv::rectangle(lienzoCam_, lleno, cv::Scalar(0, 255, 255), cv::FILLED);
        }
    }

    // Aviso esperar/tirar: en la camara siempre como banda inferior.
    dibujarAviso(lienzoCam_, estado.aviso, false);
    cv::imshow(ventanaCamara_, lienzoCam_);
    // Cada ~0.5 s se devuelve al fondo (por si alguien la activo).
    static int refrescos = 0;
    if (++refrescos % 15 == 0) camaraAlFondo();
}

void VentanasJuego::mostrarAvisoCamara() {
    if (lienzoCam_.empty()) return;
    cv::Mat aviso = lienzoCam_.clone();
    cv::putText(aviso, "CAMARA NO DISPONIBLE", cv::Point(40, 220),
                cv::FONT_HERSHEY_SIMPLEX, 0.9, cv::Scalar(0, 0, 255), 2);
    cv::putText(aviso, "Reconectando...", cv::Point(40, 260),
                cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(255, 255, 255), 1);
    cv::imshow(ventanaCamara_, aviso);
    camaraAlFondo();
}

void VentanasJuego::traerTableroAlFrente() const {
#ifdef _WIN32
    HWND hTab = ventanaPorTitulo(ventanaTablero_);
    if (hTab) {
        // Con 2 pistas no se le quita el teclado a la otra pista.
        if (!pista::varias() || focoEnEsteProceso() || GetForegroundWindow() == nullptr)
            SetForegroundWindow(hTab);
        SetWindowPos(hTab, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
#endif
}

bool VentanasJuego::tieneTeclado() const {
#ifdef _WIN32
    return focoEnEsteProceso();
#else
    return true;
#endif
}

bool VentanasJuego::activarOtraPista() const { return activarPista(pista::otra()); }

int VentanasJuego::esperarTecla(int ms) const {
    return cv::waitKey(ms);
}

void VentanasJuego::cerrar() const {
    cv::destroyAllWindows();
}

#pragma once

#include "marcador.h"
#include "vision/tipos.h"
#include "vision/validador_pinos.h"

#include <opencv2/opencv.hpp>
#include <string>
#include <vector>

// Reparto de ventanas entre monitores (proceso DPI-aware, pixeles reales):
// el tablero va fullscreen al monitor secundario (el conectado) y la camara
// queda en el monitor principal.
struct RepartoPantallas {
    cv::Rect monitorTablero;
    cv::Rect monitorCamara;
    bool tableroEnSecundario = false;
    // Dos pistas (pista.h): mitad del area util del monitor del tablero que
    // le toca a esta pista (Pista 1 izquierda, Pista 2 derecha). Con una sola
    // pista queda vacio y el tablero va maximizado como siempre.
    cv::Rect zonaPista;
    cv::Rect zonaCamara;   // ventana de la camara de esta pista (al fondo)
};

RepartoPantallas repartirPantallas();

// Preguntas de inicio en la interfaz: cantidad de jugadores (4 a 8) y el
// nombre de cada uno. ESC cancela y juega con 4 jugadores por defecto.
std::vector<std::string> pedirConfiguracionInterfaz(const cv::Rect& monitor);

// Mitad n (1 = izquierda, 2 = derecha) de un rectangulo de pantalla.
cv::Rect mitadPantalla(const cv::Rect& r, int n);

// Estado que la aplicacion entrega a la ventana de la camara para el HUD.
// Aviso para los jugadores: cuando esperar y cuando tirar, mas el resultado
// de cada tiro, la revision de un tiro dudoso y la confirmacion de R / ESC.
struct AvisoPista {
    enum Estado {
        NINGUNO,
        ESPERE,          // banda roja con cuenta regresiva
        TU_TURNO,        // grande 2 s, luego banda verde
        TIRO_EN_CURSO,   // banda azul
        REVISANDO,       // banda naranja: tiro dudoso, falta captura manual
        STRIKE,          // resultado grande (dorado)
        SPARE,           // resultado grande (verde)
        RESULTADO,       // resultado grande "N PINOS" (azul)
        CONFIRMAR        // banda morada: "Presiona R otra vez..."
    };
    Estado estado = NINGUNO;
    std::string texto;
    bool grande = false;   // recuadro grande al centro (si no, banda abajo)
};

// Alto de la banda inferior de avisos para una imagen de ese alto. En el
// tablero esa franja queda reservada: el marcador no se dibuja ahi.
int altoBandaAviso(int altoImagen);

// Dibuja el aviso sobre img (tablero o camara).
void dibujarAviso(cv::Mat& img, const AvisoPista& aviso, bool permitirGrande);

struct DatosTablero;

struct EstadoVista {
    int pinosEnPie = 0;
    int validando = 0;
    int esperados = -1;
    int ultimoTiro = -1;
    double msIA = 0.0;
    bool hayBola = false;
    bool hayBarra = false;
    bool tiroEnCurso = false;
    bool puntosRegistrados = false;
    bool cambioPendiente = false;
    bool pausaMaquina = false;
    bool luzAzul = false;
    bool camaraBN = false;  // luz blanca: camara en blanco y negro
    // Luz azul: franjas rojas (diagnostico en la vista de la camara)
    std::vector<cv::Rect> cuellos;      // pares de franjas encontrados
    std::vector<cv::Rect> cajasFranja;  // pinos agregados por franjas
    int cuellosConfirmados = 0;         // cuellos dentro de cajas de la IA
    std::string alerta;   // aviso al operador (vacio = sin aviso)
    AvisoPista aviso;     // esperar / tirar (tambien en el tablero)
};

// Ventanas del juego: tablero fullscreen y camara en ventana normal.
// Toda la parte visual queda aqui, fuera de la logica de deteccion.
class VentanasJuego {
public:
    void crear(const RepartoPantallas& reparto);
    void ajustarEscala(int filasMarcador);

    // revisando: resalta en naranja el frame en curso del jugador actual
    // (tiro dudoso que el operador debe capturar).
    void mostrarTablero(const BowlingGame& juego, int pinosEnPie, int ultimoTiro,
                        const AvisoPista& aviso = AvisoPista(), bool revisando = false);
    // Tablero rediseñado (interfaz/tablero.h): encabezado con logo y reloj,
    // franja de aviso, tabla con la fila en turno destacada y diagrama de pinos.
    void mostrarTablero(const BowlingGame& juego, const DatosTablero& datos);
    // Diseño anterior (marcador.cpp), por si hay que comparar.
    void mostrarTableroAnterior(const BowlingGame& juego, int pinosEnPie, int ultimoTiro,
                                const AvisoPista& aviso = AvisoPista(), bool revisando = false);
    void mostrarCamara(const cv::Mat& frame,
                       const std::vector<Deteccion>& detecciones,
                       const std::vector<ValidadorPinos::Pino>& pinos,
                       const cv::Rect& barraDetectada,
                       const BowlingGame& juego,
                       const EstadoVista& estado,
                       const std::string& dispositivo);
    void mostrarAvisoCamara();
    void traerTableroAlFrente() const;
    // Dos pistas: esta pista tiene el teclado (su tablero, su camara o su
    // configuracion es la ventana activa).
    bool tieneTeclado() const;
    // TAB: pasa el teclado al tablero de la otra pista. false si no esta abierta.
    bool activarOtraPista() const;
    int esperarTecla(int ms) const;
    void cerrar() const;

private:
    std::string ventanaTablero_;
    std::string ventanaCamara_;
    cv::Mat lienzoCam_;
    cv::Mat lienzoTab_;
    cv::Mat logo_;
    cv::Mat vistaCam_;
    int anchoTab_ = 0;
    int altoTab_ = 0;
    int filasMarcador_ = 4;
    double escalaTablero_ = 1.0;
};

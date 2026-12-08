#ifndef BOLICHE_INTELIGENTE_MARCADOR_H
#define BOLICHE_INTELIGENTE_MARCADOR_H

#include <string>
#include <vector>
#include <opencv2/opencv.hpp>

class Jugador {
public:
    explicit Jugador(const std::string& nombre = "Jugador");

    std::string nombre;
    std::vector<std::vector<int>> frames;

    int frameActual() const;
    bool frameNecesitaTiro(int fi) const;
    bool necesitaTiro() const;
    bool terminado() const;
    std::string validarTiro(int pinos) const;
    void registrarTiro(int pinos);
    int pinosEnPieEsperados() const;
    int numeroTiro() const;
    std::vector<int> calcularPuntuacion() const;
    int total() const;
};

class BowlingGame {
public:
    explicit BowlingGame(const std::vector<std::string>& nombres = {});

    // Registra los puntos del tiro actual SIN avanzar el turno. El avance
    // espera a que la barra barredora lo confirme.
    bool registrarPuntos(int pinos, std::string& error);

    // Confirma que el tiro termino (barra detectada): avanza al siguiente
    // jugador si el frame quedo completo; si no, deja el mismo jugador para
    // el segundo tiro.
    bool confirmarCambioTurno();
    bool cambioTurnoPendiente() const { return cambioPendiente_; }

    // Registra y avanza en la misma llamada. Es el camino de los tiros
    // manuales; la camara usa registrarPuntos + confirmarCambioTurno.
    bool agregarTiro(int pinos, std::string& error);
    // Corrige HACIA ABAJO el primer tiro del frame actual del jugador actual
    // (frame con un solo tiro, sin strike). Se usa cuando, tras el acomodo de
    // la maquina, quedan mas pinos en pie de los que el marcador esperaba.
    bool corregirPrimerTiro(int nuevo, std::string& mensaje);

    // Corrige el ULTIMO tiro registrado (tecla C). Valida las reglas del
    // frame con el valor nuevo y ajusta el turno si el frame cambia de estado
    // (p. ej. un strike falso 10 -> 9 devuelve el turno al mismo jugador para
    // su segundo tiro). Como es el ultimo tiro, nadie ha tirado despues.
    bool corregirUltimoTiro(int nuevo, std::string& mensaje);
    // Borra el ULTIMO tiro registrado (tecla Z, "repetir tiro"): el turno
    // vuelve a ese jugador y tiro, como si no hubiera tirado. Se puede
    // repetir para borrar varios tiros hacia atras.
    bool deshacerUltimoTiro(std::string& mensaje);
    bool hayUltimoTiro() const { return ultimoJugador_ >= 0; }
    int ultimoJugador() const { return ultimoJugador_; }
    int ultimoFrame() const { return ultimoFrame_; }
    int ultimoIndice() const { return ultimoIndice_; }
    const Jugador& jugadorActual() const;
    int indiceJugadorActual() const;
    bool juegoTerminado() const;
    const std::vector<Jugador>& jugadores() const;
    void reiniciar(const std::vector<std::string>& nombres = {});
    int pinosEnPieEsperados() const;

private:
    std::vector<Jugador> jugadores_;
    int actual_ = 0;
    bool terminado_ = false;
    bool cambioPendiente_ = false;   // puntos registrados, falta la barra
    int framePendiente_ = -1;        // frame del tiro registrado
    int ultimoJugador_ = -1;         // posicion del ultimo tiro registrado
    int ultimoFrame_ = -1;
    int ultimoIndice_ = -1;
    struct PosTiro { int jugador, frame, indice; };
    std::vector<PosTiro> historial_;  // tiros registrados, en orden
};

std::string formatearTiros(const std::vector<int>& tiros);

// Maximo de pinos que se pueden registrar en el tiro actual segun las reglas
int pinosMaximosPermitidos(const Jugador& j);

// Registra los puntos al caer los pinos. Si el conteo es imposible segun las
// reglas, se descarta (no se ajusta) y devuelve false con el motivo. No
// avanza el turno: eso lo confirma la barra con confirmarCambioTurno().
bool registrarPuntos(BowlingGame& juego, int pinos, std::string& mensaje);

// Registra y avanza el turno de inmediato (tiros manuales de la interfaz).
// Un valor imposible se rechaza.
bool registrarTiro(BowlingGame& juego, int pinos, std::string& mensaje);

// Pinos en pie que dejo el primer tiro de un frame: es el tope del segundo
// tiro del MISMO jugador y frame. Se anota con el jugador que tiro de verdad
// (despues de confirmar un cambio de turno pendiente), no con el que el
// marcador mostraba antes.
struct CachePrimerTiro {
    int pie = -1;
    int frame = -1;
    int jugador = -1;
    void limpiar() { pie = frame = jugador = -1; }
    // Tope para el tiro actual, o -1 si no aplica.
    int pieParaTiroActual(const BowlingGame& juego) const;
};

// Registra un tiro (vision: manual=false; teclado: manual=true), pasa el
// turno de inmediato si corresponde y actualiza el cache del primer tiro.
bool registrarConCache(BowlingGame& juego, CachePrimerTiro& cache, int pinos, bool manual,
                       std::string& mensaje);

// Tipo del ULTIMO tiro registrado, para el aviso grande del resultado.
// Cuenta los pinos que habia en pie antes del tiro (en el frame 10 el rack
// se repone tras strike o spare): STRIKE = tumbo 10 con el rack completo,
// SPARE = tumbo todos los que quedaban. pinos recibe el valor del tiro.
enum class TipoResultado { NINGUNO, PINOS, SPARE, STRIKE };
TipoResultado tipoUltimoTiro(const BowlingGame& juego, int& pinos);

// Dibuja el marcador. pinosEnPie y ultimoTiro son opcionales: si se pasan,
// se muestran en el pie de pagina junto a los puntos del ultimo tiro.
// escala agranda/reduce todo el marcador (1.0 = tamano original).
// resaltarRevision pinta en naranja el frame en curso del jugador actual.
cv::Mat dibujarMarcador(const BowlingGame& juego, int pinosEnPie = -1, int ultimoTiro = -1,
                        double escala = 1.0, bool resaltarRevision = false);

#endif //BOLICHE_INTELIGENTE_MARCADOR_H

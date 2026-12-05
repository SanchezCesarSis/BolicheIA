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

// Dibuja el marcador. pinosEnPie y ultimoTiro son opcionales: si se pasan,
// se muestran en el pie de pagina junto a los puntos del ultimo tiro.
// escala agranda/reduce todo el marcador (1.0 = tamano original).
cv::Mat dibujarMarcador(const BowlingGame& juego, int pinosEnPie = -1, int ultimoTiro = -1,
                        double escala = 1.0);

#endif //BOLICHE_INTELIGENTE_MARCADOR_H

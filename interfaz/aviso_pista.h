#pragma once

#include "interfaz/interfaz.h"
#include "marcador.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

// ------------------------------------------------------------------
// Decide el aviso para los jugadores (tablero y camara):
//   ESPERE         pausa de acomodo, barra a la vista o pinos aun no quietos
//                  (banda roja abajo con cuenta regresiva: no tapa el marcador)
//   TU TURNO       pausa terminada, sin barra, pinos quietos ~1 s
//                  (grande 2 s al centro, luego banda verde)
//   TIRO EN CURSO  la bola armo el tiro
// Cada cambio debe sostenerse MS_SOSTENER antes de mostrarse (la barra se
// detecta a ratos y no debe parpadear). Excepciones inmediatas: el inicio
// de la pausa y el tiro en curso, que son senales firmes.
// ------------------------------------------------------------------
class CalculadorAviso {
public:
    static constexpr int64_t MS_SOSTENER = 1000;      // anti-parpadeo
    static constexpr int64_t MS_RACK_QUIETO = 1000;   // pinos quietos para "tira"
    static constexpr int64_t MS_TURNO_GRANDE = 2000;  // "TU TURNO" en grande
    static constexpr int64_t MS_FALLBACK = 4000;      // tras la pausa, aunque no se vean pinos

    AvisoPista actualizar(int64_t ahoraMs, bool terminado, const std::string& nombre,
                          bool pausa, int64_t msRestantesPausa, bool hayBarra,
                          bool tiroEnCurso, int pinosRack) {
        if (pausaPrevia_ && !pausa) finPausaMs_ = ahoraMs;
        pausaPrevia_ = pausa;
        if (pinosRack != rackPrevio_) {
            rackPrevio_ = pinosRack;
            rackCambioMs_ = ahoraMs;
        }

        AvisoPista::Estado deseado;
        if (terminado) {
            deseado = AvisoPista::NINGUNO;
        } else if (tiroEnCurso && !pausa) {
            deseado = AvisoPista::TIRO_EN_CURSO;
        } else {
            const bool rackQuieto =
                pinosRack > 0 && (ahoraMs - rackCambioMs_) >= MS_RACK_QUIETO;
            const bool fallback = finPausaMs_ > 0 && (ahoraMs - finPausaMs_) >= MS_FALLBACK;
            const bool listo = !pausa && !hayBarra && (rackQuieto || fallback);
            deseado = listo ? AvisoPista::TU_TURNO : AvisoPista::ESPERE;
        }

        const bool inmediato = deseado == AvisoPista::TIRO_EN_CURSO ||
                               deseado == AvisoPista::NINGUNO ||
                               (deseado == AvisoPista::ESPERE && pausa) || primero_;
        if (deseado == estado_) {
            candidatoDesdeMs_ = 0;
        } else if (inmediato) {
            cambiar(deseado, ahoraMs);
        } else {
            if (deseado != candidato_ || candidatoDesdeMs_ == 0) {
                candidato_ = deseado;
                candidatoDesdeMs_ = ahoraMs;
            }
            if ((ahoraMs - candidatoDesdeMs_) >= MS_SOSTENER) cambiar(deseado, ahoraMs);
        }
        primero_ = false;

        // Cambio de jugador con "TU TURNO" ya en pantalla: se vuelve a mostrar
        // en grande para el jugador nuevo.
        if (estado_ == AvisoPista::TU_TURNO && nombre != nombre_) estadoDesdeMs_ = ahoraMs;
        nombre_ = nombre;

        AvisoPista a;
        a.estado = estado_;
        switch (estado_) {
            case AvisoPista::ESPERE: {
                a.texto = "ESPERE: la maquina acomoda los pinos";
                if (pausa && msRestantesPausa > 0)
                    a.texto += " (" + std::to_string((msRestantesPausa + 999) / 1000) + " s)";
                a.grande = false;   // banda: el marcador sigue a la vista
                break;
            }
            case AvisoPista::TU_TURNO:
                a.texto = "TU TURNO: " + mayusculas(nombre);
                a.grande = (ahoraMs - estadoDesdeMs_) < MS_TURNO_GRANDE;
                break;
            case AvisoPista::TIRO_EN_CURSO:
                a.texto = "TIRO EN CURSO...";
                a.grande = false;
                break;
            default:
                break;
        }
        return a;
    }

    void reiniciar() { *this = CalculadorAviso(); }

private:
    void cambiar(AvisoPista::Estado e, int64_t ahoraMs) {
        estado_ = e;
        estadoDesdeMs_ = ahoraMs;
        candidatoDesdeMs_ = 0;
    }
    static std::string mayusculas(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return (char)std::toupper(c); });
        return s;
    }

    AvisoPista::Estado estado_ = AvisoPista::NINGUNO;
    AvisoPista::Estado candidato_ = AvisoPista::NINGUNO;
    int64_t candidatoDesdeMs_ = 0;
    int64_t estadoDesdeMs_ = 0;
    int64_t finPausaMs_ = 0;
    int64_t rackCambioMs_ = 0;
    int rackPrevio_ = -2;
    bool pausaPrevia_ = false;
    bool primero_ = true;
    std::string nombre_;
};

// ------------------------------------------------------------------
// Resultado del tiro recien registrado: "STRIKE!", "SPARE!" o "N PINOS",
// grande al centro durante MS_RESULTADO. Tiene prioridad sobre ESPERE.
// ------------------------------------------------------------------
inline constexpr int64_t MS_RESULTADO = 2000;

inline AvisoPista avisoResultado(TipoResultado tipo, int pinos) {
    AvisoPista a;
    a.grande = true;
    switch (tipo) {
        case TipoResultado::STRIKE: a.estado = AvisoPista::STRIKE; a.texto = "STRIKE!"; break;
        case TipoResultado::SPARE: a.estado = AvisoPista::SPARE; a.texto = "SPARE!"; break;
        case TipoResultado::PINOS:
            a.estado = AvisoPista::RESULTADO;
            a.texto = std::to_string(pinos) + (pinos == 1 ? " PINO" : " PINOS");
            break;
        default: a.grande = false; break;
    }
    return a;
}

// ------------------------------------------------------------------
// Confirmacion de teclas peligrosas (R reinicia, ESC cierra): hay que
// presionarlas dos veces dentro de MS_VENTANA. Cualquier otra tecla, o que
// pase el tiempo, cancela.
// ------------------------------------------------------------------
class ConfirmacionTecla {
public:
    static constexpr int64_t MS_VENTANA = 3000;

    // Devuelve true si esta pulsacion confirma (segunda de la misma tecla).
    bool pulsar(int tecla, int64_t ahoraMs) {
        tecla = normalizar(tecla);
        if (pendiente_ == tecla && (ahoraMs - desdeMs_) <= MS_VENTANA) {
            pendiente_ = 0;
            return true;
        }
        pendiente_ = tecla;
        desdeMs_ = ahoraMs;
        return false;
    }
    // Una tecla distinta (o el tiempo) cancela la espera.
    void otraTecla() { pendiente_ = 0; }
    bool activa(int64_t ahoraMs) const {
        return pendiente_ != 0 && (ahoraMs - desdeMs_) <= MS_VENTANA;
    }
    std::string texto() const {
        if (pendiente_ == 'R') return "Presiona R otra vez para reiniciar la partida";
        if (pendiente_ == 27) return "Presiona ESC otra vez para salir";
        return "";
    }

private:
    static int normalizar(int t) { return (t == 'r') ? 'R' : t; }
    int pendiente_ = 0;
    int64_t desdeMs_ = 0;
};

// ------------------------------------------------------------------
// Aviso final que se muestra, por prioridad:
//   1. confirmacion de R / ESC (banda morada)
//   2. resultado del tiro (grande, ~2 s)
//   3. REVISANDO TIRO (banda naranja) en lugar de ESPERE: tiro dudoso que
//      el operador debe capturar. Cuando toca tirar, se muestra TU TURNO /
//      TIRO EN CURSO y la casilla sigue resaltada en el tablero.
//   4. ESPERE / TU TURNO / TIRO EN CURSO
// ------------------------------------------------------------------
inline AvisoPista componerAviso(const AvisoPista& base, const std::string& confirmacion,
                                const AvisoPista* resultado, bool revisando) {
    if (!confirmacion.empty()) {
        AvisoPista a;
        a.estado = AvisoPista::CONFIRMAR;
        a.texto = confirmacion;
        return a;
    }
    if (resultado && resultado->estado != AvisoPista::NINGUNO) return *resultado;
    if (revisando &&
        (base.estado == AvisoPista::ESPERE || base.estado == AvisoPista::NINGUNO)) {
        AvisoPista a;
        a.estado = AvisoPista::REVISANDO;
        a.texto = "REVISANDO TIRO...";
        return a;
    }
    return base;
}

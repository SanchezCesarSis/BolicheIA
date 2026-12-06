#pragma once

#include "interfaz/interfaz.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

// ------------------------------------------------------------------
// Decide el aviso para los jugadores (tablero y camara):
//   ESPERE         pausa de acomodo, barra a la vista o pinos aun no quietos
//   TU TURNO       pausa terminada, sin barra, pinos quietos ~1 s
//   TIRO EN CURSO  la bola armo el tiro
// Cada cambio debe sostenerse MS_SOSTENER antes de mostrarse (la barra se
// detecta a ratos y no debe parpadear). Excepciones inmediatas: el inicio
// de la pausa y el tiro en curso, que son senales firmes.
// ------------------------------------------------------------------
class CalculadorAviso {
public:
    static constexpr int64_t MS_SOSTENER = 1000;      // anti-parpadeo
    static constexpr int64_t MS_RACK_QUIETO = 1000;   // pinos quietos para "tira"
    static constexpr int64_t MS_TURNO_GRANDE = 3000;  // "TU TURNO" en grande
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
                a.grande = true;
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

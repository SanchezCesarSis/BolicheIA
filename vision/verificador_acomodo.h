#pragma once

#include <cstdint>

// ------------------------------------------------------------------
// Verificacion del primer tiro despues del acomodo de la maquina.
//
// Tras el primer tiro de un frame la maquina levanta los pinos que quedaron,
// barre y los vuelve a bajar. Al terminar la pausa de acomodo se ve el rack
// real del segundo tiro. Si hay MAS pinos en pie de los que el marcador
// espera, el primer tiro se conto de mas y se puede corregir:
//     primer tiro corregido = 10 - pinos en pie vistos
// Solo se corrige hacia abajo (si se ven MENOS, lo normal es que la IA no
// vea algun pino) y solo con un conteo quieto antes de que aparezca la bola.
// ------------------------------------------------------------------
class VerificadorAcomodo {
public:
    static constexpr int64_t MS_ESTABLE = 1500;   // conteo quieto este tiempo
    static constexpr int64_t MS_MAXIMO = 10000;   // se abandona tras este tiempo

    // Al terminar la pausa tras un primer tiro abierto. esperados: pinos en pie
    // que el marcador espera (1-9).
    void iniciar(int64_t ahoraMs, int esperados) {
        activo_ = esperados >= 1 && esperados <= 9;
        esperados_ = esperados;
        inicioMs_ = ahoraMs;
        estableDesdeMs_ = ahoraMs;
        ultimo_ = -1;
    }
    void cancelar() { activo_ = false; }
    bool activo() const { return activo_; }

    // Devuelve el conteo de pinos en pie ya confirmado (y desactiva el
    // verificador) o -1 mientras no hay decision. hayBola/hayBarra/tiroEnCurso
    // cancelan: el conteo ya no es el del rack quieto.
    int actualizar(int vistos, bool hayBola, bool hayBarra, bool tiroEnCurso, int64_t ahoraMs) {
        if (!activo_) return -1;
        if (hayBola || hayBarra || tiroEnCurso || (ahoraMs - inicioMs_) > MS_MAXIMO) {
            activo_ = false;
            return -1;
        }
        if (vistos != ultimo_) {
            ultimo_ = vistos;
            estableDesdeMs_ = ahoraMs;
            return -1;
        }
        if (vistos > 0 && (ahoraMs - estableDesdeMs_) >= MS_ESTABLE) {
            activo_ = false;
            return vistos;
        }
        return -1;
    }

    int esperados() const { return esperados_; }

private:
    bool activo_ = false;
    int esperados_ = -1;
    int64_t inicioMs_ = 0;
    int64_t estableDesdeMs_ = 0;
    int ultimo_ = -1;
};

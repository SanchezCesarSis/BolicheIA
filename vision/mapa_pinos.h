#pragma once

#include <opencv2/opencv.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// ------------------------------------------------------------------
// Que pino (1-10) esta en pie, para el diagrama del tablero.
//
// La IA solo da cajas, sin numero de pino. El mapa se APRENDE solo: cuando
// se ven los 10 pinos quietos MS_APRENDER, se guarda la base de cada uno y
// se numeran por filas. Dos ajustes (configuracion.h):
// - atrasArriba = true: la camara ve el rack de frente, como el jugador; la
//   fila de atras (7-8-9-10) queda ARRIBA en la imagen y el pino 1 abajo.
//   false: la fila de atras es la mas cercana a la camara (abajo).
// - espejo = true: el pino 7 queda a la DERECHA de la imagen. false: a la
//   izquierda, como lo ve el jugador.
// Despues, cada caja en pie se asigna al lugar aprendido mas cercano.
// ------------------------------------------------------------------
class MapaPinos {
public:
    static constexpr int64_t MS_APRENDER = 1500;

    explicit MapaPinos(bool espejo = false, bool atrasArriba = true)
        : espejo_(espejo), atrasArriba_(atrasArriba) { estado_.fill(-1); }

    // enPie: cajas de los pinos que se ven en pie ahora. Durante la pausa de
    // acomodo no se actualiza (la maquina mueve los pinos).
    void actualizar(const std::vector<cv::Rect>& enPie, int64_t ahoraMs, bool pausa) {
        if (pausa) {
            desde10Ms_ = -1;
            return;
        }
        if (enPie.size() == 10) {
            if (desde10Ms_ < 0) desde10Ms_ = ahoraMs;
            if (ahoraMs - desde10Ms_ >= MS_APRENDER) aprender(enPie);
        } else {
            desde10Ms_ = -1;
        }
        if (!listo_) return;

        estado_.fill(0);
        std::array<bool, 10> ocupado{};
        // Asignacion voraz por distancia: primero los pares mas cercanos.
        struct Par { double d; int caja; int pino; };
        std::vector<Par> pares;
        for (int c = 0; c < (int)enPie.size(); ++c) {
            const cv::Point2f b = base(enPie[c]);
            for (int p = 0; p < 10; ++p) pares.push_back({cv::norm(b - pos_[p]), c, p});
        }
        std::sort(pares.begin(), pares.end(), [](const Par& a, const Par& b) { return a.d < b.d; });
        std::vector<bool> usada(enPie.size(), false);
        for (const Par& par : pares) {
            if (par.d > radio_ || usada[par.caja] || ocupado[par.pino]) continue;
            usada[par.caja] = true;
            ocupado[par.pino] = true;
            estado_[par.pino] = 1;
        }
    }

    bool listo() const { return listo_; }
    // estado()[i] es el pino i+1: 1 en pie, 0 caido, -1 sin dato.
    const std::array<int, 10>& estado() const { return estado_; }
    const std::array<cv::Point2f, 10>& posiciones() const { return pos_; }
    void olvidar() { *this = MapaPinos(espejo_, atrasArriba_); }

    // Numera 10 bases: devuelve, para cada pino 1-10 (indice 0-9), el indice
    // de la base que le toca.
    static std::array<int, 10> numerar(const std::vector<cv::Point2f>& bases, bool espejo,
                                       bool atrasArriba = true) {
        std::vector<int> idx(bases.size());
        for (int i = 0; i < (int)idx.size(); ++i) idx[i] = i;
        // Primero la fila de atras: arriba (y menor) si la camara ve el rack
        // de frente, abajo (y mayor) si lo ve desde atras.
        std::sort(idx.begin(), idx.end(), [&](int a, int b) {
            return atrasArriba ? bases[a].y < bases[b].y : bases[a].y > bases[b].y;
        });
        std::array<int, 10> res{};
        // Filas: 7-10 (4 pinos), 4-6 (3), 2-3 (2), 1 (1).
        const int inicioFila[4] = {0, 4, 7, 9};
        const int tamFila[4] = {4, 3, 2, 1};
        const int primerPino[4] = {7, 4, 2, 1};
        for (int f = 0; f < 4; ++f) {
            std::vector<int> fila(idx.begin() + inicioFila[f],
                                  idx.begin() + inicioFila[f] + tamFila[f]);
            std::sort(fila.begin(), fila.end(), [&](int a, int b) {
                return espejo ? bases[a].x > bases[b].x : bases[a].x < bases[b].x;
            });
            for (int k = 0; k < tamFila[f]; ++k) res[primerPino[f] - 1 + k] = fila[k];
        }
        return res;
    }

private:
    static cv::Point2f base(const cv::Rect& r) {
        return cv::Point2f(r.x + r.width * 0.5f, (float)(r.y + r.height));
    }

    void aprender(const std::vector<cv::Rect>& cajas) {
        std::vector<cv::Point2f> bases;
        std::vector<float> anchos;
        for (const cv::Rect& r : cajas) {
            bases.push_back(base(r));
            anchos.push_back((float)r.width);
        }
        const std::array<int, 10> orden = numerar(bases, espejo_, atrasArriba_);
        for (int p = 0; p < 10; ++p) pos_[p] = bases[orden[p]];
        // Radio de asignacion: media distancia al vecino mas cercano (minimo
        // medio ancho de pino), para no confundir pinos vecinos.
        std::vector<double> vecinos;
        for (int a = 0; a < 10; ++a) {
            double mejor = 1e9;
            for (int b = 0; b < 10; ++b)
                if (a != b) mejor = std::min(mejor, (double)cv::norm(pos_[a] - pos_[b]));
            vecinos.push_back(mejor);
        }
        std::nth_element(vecinos.begin(), vecinos.begin() + 5, vecinos.end());
        std::nth_element(anchos.begin(), anchos.begin() + 5, anchos.end());
        radio_ = std::max(vecinos[5] * 0.6, anchos[5] * 0.5);
        listo_ = true;
    }

    bool espejo_ = false;
    bool atrasArriba_ = true;
    bool listo_ = false;
    int64_t desde10Ms_ = -1;
    double radio_ = 0.0;
    std::array<cv::Point2f, 10> pos_{};
    std::array<int, 10> estado_{};
};

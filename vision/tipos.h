#pragma once

#include <opencv2/core.hpp>

// Una deteccion ya filtrada por NMS. El NMS se hace por clase para que un pin
// no sea eliminado por la caja de la bola.
struct Deteccion {
    cv::Rect box;
    float confianza = 0.0f;
    int clase = -1;
    // Pino de la segunda pasada: confianza por debajo del umbral normal.
    // Solo vale si esta detras de otro pino (aplicacion.cpp).
    bool debil = false;
};

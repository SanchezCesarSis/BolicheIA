#pragma once

#include <opencv2/core.hpp>

#include <algorithm>

// ------------------------------------------------------------------
// Pino tapado por otro (version-5).
//
// La camara ve el rack de frente: el pino 5 queda justo detras del 1 y el 8
// detras del 2. El de atras solo asoma la cabeza por encima del de enfrente
// y YOLO lo pierde o lo ve con poca confianza. "atras" esta detras de
// "frente" si:
//   - comparten al menos la mitad del ancho de "atras" (estan alineados),
//   - la base de "frente" queda mas abajo en la imagen (esta mas cerca),
//   - la cabeza de "atras" queda por encima de la de "frente" (asoma),
//   - no son la misma caja (IoU baja).
// ------------------------------------------------------------------
inline bool pinoDetrasDe(const cv::Rect& atras, const cv::Rect& frente) {
    if (atras.width <= 0 || atras.height <= 0 || frente.width <= 0 || frente.height <= 0)
        return false;

    const int x1 = std::max(atras.x, frente.x);
    const int x2 = std::min(atras.x + atras.width, frente.x + frente.width);
    if (x2 - x1 < 0.5 * atras.width) return false;

    const int baseAtras = atras.y + atras.height;
    const int baseFrente = frente.y + frente.height;
    if (baseFrente <= baseAtras + 0.03 * atras.height) return false;
    if (atras.y >= frente.y) return false;

    const cv::Rect inter = atras & frente;
    const double areaInter = (double)inter.area();
    const double areaUnion = (double)atras.area() + (double)frente.area() - areaInter;
    if (areaUnion > 0.0 && areaInter / areaUnion >= 0.55) return false;
    return true;
}

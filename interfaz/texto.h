#pragma once

#include <opencv2/opencv.hpp>

#include <string>

// ------------------------------------------------------------------
// Ayudas de texto para las fuentes Hershey de OpenCV (tablero, HUD y
// avisos). Los nombres solo admiten letras A-Z (sin ñ ni acentos: Hershey
// no los tiene), asi que basta con envolver putText / getTextSize.
// ------------------------------------------------------------------

// Mayusculas ASCII.
inline std::string mayusculasEs(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    }
    return s;
}

inline cv::Size medirTexto(const std::string& s, int fuente, double escala, int grosor,
                           int* base = nullptr) {
    int b = 0;
    const cv::Size t = cv::getTextSize(s, fuente, escala, grosor, &b);
    if (base) *base = b;
    return t;
}

inline void ponerTexto(cv::Mat& img, const std::string& s, cv::Point org, int fuente,
                       double escala, const cv::Scalar& color, int grosor,
                       int linea = cv::LINE_AA) {
    cv::putText(img, s, org, fuente, escala, color, grosor, linea);
}

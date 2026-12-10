#pragma once

#include <opencv2/opencv.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

// ------------------------------------------------------------------
// Pinos guiados por las franjas rojas del cuello (solo con LUZ AZUL).
//
// Con la luz azul el cuerpo del pino se pierde en el fondo azul, pero las
// dos franjas rojas del cuello brillan en magenta y se ven aunque el pino
// este detras de otro (el 5 detras del 1, el 8 detras del 2...). Cada pino
// en pie tiene DOS franjas horizontales, una encima de la otra:
//
//   1. Mascara magenta: R alto y R mucho mayor que G (el fondo azul tiene
//      R bajo; la madera/reflejos se descartan por forma).
//   2. Manchas horizontales (ancho >= 1.4 x alto, rellenas) = franjas.
//   3. Un CUELLO es un par de franjas apiladas: se solapan en horizontal y
//      la de abajo empieza a menos de 2.5 alturas de la de arriba. Asi una
//      raya suelta (reflejo, pino acostado, el piso) no cuenta.
//   4. Cada cuello se empareja con una caja de la IA que lo contenga. Los
//      cuellos SIN caja son pinos que la IA no vio: se crea su caja con las
//      proporciones aprendidas de los pares cuello-caja del mismo cuadro
//      (o las de por defecto). Nunca se pasa de 10 pinos en total.
// ------------------------------------------------------------------
struct CuelloPino {
    cv::Rect arriba;
    cv::Rect abajo;
    cv::Rect zona() const { return arriba | abajo; }
};

struct ResultadoFranjas {
    std::vector<CuelloPino> cuellos;    // pares de franjas encontrados
    std::vector<cv::Rect> cajasNuevas;  // pinos que la IA no tenia
    int confirmadas = 0;                // cajas de la IA con su cuello
    std::vector<cv::Rect> cajasConCuello;  // esas cajas (cada una con un cuello distinto)
};

namespace franjas {

// Umbrales de color (BGR, 0-255) y forma. Medidos sobre la captura del
// 10/12/2026 con luz azul: franjas R~200-245, G~0; fondo azul R<60.
inline constexpr int R_MIN = 60;
inline constexpr int R_MENOS_G_MIN = 45;
inline constexpr double ASPECTO_MIN = 1.2;   // ancho / alto de la franja de arriba
inline constexpr double RELLENO_MIN = 0.45;  // area / (ancho x alto)
// Proporciones por defecto de la caja del pino respecto al ancho del cuello
// (captura del 10/12: caja ~1.9 anchos de ancho, ~8.5 de alto, base a ~6.1
// anchos por debajo de la franja de arriba).
inline constexpr double CAJA_ANCHO = 1.9;
inline constexpr double CAJA_ALTO = 8.5;
inline constexpr double CAJA_BASE = 6.1;
// Cuellos dentro de cajas de la IA necesarios para crear pinos nuevos.
inline constexpr int MIN_CONFIRMADOS = 3;

inline cv::Mat mascaraMagenta(const cv::Mat& bgr) {
    std::vector<cv::Mat> c;
    cv::split(bgr, c);
    cv::Mat rMenosG, m1, m2, m;
    cv::subtract(c[2], c[1], rMenosG);
    cv::threshold(rMenosG, m1, R_MENOS_G_MIN, 255, cv::THRESH_BINARY);
    cv::threshold(c[2], m2, R_MIN, 255, cv::THRESH_BINARY);
    cv::bitwise_and(m1, m2, m);
    static const cv::Mat cierre = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(9, 1));
    static const cv::Mat apertura = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3));
    cv::morphologyEx(m, m, cv::MORPH_CLOSE, cierre);
    cv::morphologyEx(m, m, cv::MORPH_OPEN, apertura);
    return m;
}

struct Mancha {
    cv::Rect r;
    bool franja = false;   // cumple la forma de franja (puede ir arriba)
};

// Manchas magenta. Las que tienen forma de franja pueden ser la franja de
// arriba de un cuello; cualquier mancha razonable puede ser la de abajo,
// que a menudo esta recortada por el pino de delante.
inline std::vector<Mancha> franjasHorizontales(const cv::Mat& mascara) {
    std::vector<Mancha> res;
    cv::Mat etiquetas, stats, centros;
    const int n = cv::connectedComponentsWithStats(mascara, etiquetas, stats, centros);
    const int minAncho = std::max(6, mascara.cols / 120);
    const int maxAncho = std::max(minAncho + 1, mascara.cols / 10);
    for (int i = 1; i < n; ++i) {
        const cv::Rect r(stats.at<int>(i, cv::CC_STAT_LEFT), stats.at<int>(i, cv::CC_STAT_TOP),
                         stats.at<int>(i, cv::CC_STAT_WIDTH),
                         stats.at<int>(i, cv::CC_STAT_HEIGHT));
        const int area = stats.at<int>(i, cv::CC_STAT_AREA);
        if (area < 15 || r.width > maxAncho) continue;
        if (area < RELLENO_MIN * r.area()) continue;
        const bool franja = r.width >= minAncho && r.width >= ASPECTO_MIN * r.height;
        res.push_back({r, franja});
    }
    return res;
}

inline int solapeX(const cv::Rect& a, const cv::Rect& b) {
    return std::max(0, std::min(a.x + a.width, b.x + b.width) - std::max(a.x, b.x));
}

// Pares de franjas apiladas (arriba/abajo) = cuellos de pinos en pie.
inline std::vector<CuelloPino> emparejar(std::vector<Mancha> m) {
    std::sort(m.begin(), m.end(), [](const Mancha& a, const Mancha& b) { return a.r.y < b.r.y; });
    std::vector<cv::Rect> fr;
    for (const Mancha& x : m) fr.push_back(x.r);
    std::vector<bool> usada(fr.size(), false);
    std::vector<CuelloPino> cuellos;
    for (size_t i = 0; i < fr.size(); ++i) {
        if (usada[i] || !m[i].franja) continue;
        int mejor = -1;
        double mejorDist = 1e9;
        for (size_t j = i + 1; j < fr.size(); ++j) {
            if (usada[j]) continue;
            const cv::Rect& a = fr[i];
            const cv::Rect& b = fr[j];
            const int hueco = b.y - (a.y + a.height);
            if (hueco < -a.height / 2 || hueco > 2.5 * std::max(a.height, b.height)) continue;
            if (b.height > 2 * a.height + 2) continue;
            // Se solapan en horizontal al menos la mitad de la mas angosta (la
            // de abajo puede estar tapada en parte por otro pino).
            if (solapeX(a, b) < 0.5 * std::min(a.width, b.width)) continue;
            // Mismo pino: anchos parecidos o la de abajo recortada.
            if (b.width > 1.6 * a.width) continue;
            const double d = std::abs((a.x + a.width * 0.5) - (b.x + b.width * 0.5)) + hueco;
            if (d < mejorDist) {
                mejorDist = d;
                mejor = (int)j;
            }
        }
        if (mejor >= 0) {
            usada[i] = usada[mejor] = true;
            cuellos.push_back({fr[i], fr[mejor]});
        }
    }
    return cuellos;
}

} // namespace franjas

// bgr: cuadro a color. cajasIA: pinos en pie de la IA (mismas coordenadas).
// maxPinos: tope total (10, o lo que espera el marcador).
inline ResultadoFranjas pinosPorFranjas(const cv::Mat& bgr, const std::vector<cv::Rect>& cajasIA,
                                        int maxPinos = 10) {
    ResultadoFranjas res;
    if (bgr.empty() || bgr.channels() != 3) return res;
    res.cuellos = franjas::emparejar(franjas::franjasHorizontales(franjas::mascaraMagenta(bgr)));

    // Cada caja de la IA se queda con el cuello mas centrado que tenga dentro.
    std::vector<int> cuelloDeCaja(cajasIA.size(), -1);
    std::vector<bool> cuelloUsado(res.cuellos.size(), false);
    struct Par { double d; int caja; int cuello; };
    std::vector<Par> pares;
    for (int c = 0; c < (int)cajasIA.size(); ++c) {
        const cv::Rect& caja = cajasIA[c];
        for (int k = 0; k < (int)res.cuellos.size(); ++k) {
            const cv::Rect z = res.cuellos[k].zona();
            const cv::Point centro(z.x + z.width / 2, z.y + z.height / 2);
            if (!caja.contains(centro)) continue;
            pares.push_back({std::abs(centro.x - (caja.x + caja.width * 0.5)), c, k});
        }
    }
    std::sort(pares.begin(), pares.end(), [](const Par& a, const Par& b) { return a.d < b.d; });
    std::vector<double> rAncho, rAlto, rBase, anchosCuello;
    int yMin = 1 << 30, yMax = -1;
    for (const Par& p : pares) {
        if (cuelloDeCaja[p.caja] >= 0 || cuelloUsado[p.cuello]) continue;
        cuelloDeCaja[p.caja] = p.cuello;
        cuelloUsado[p.cuello] = true;
        ++res.confirmadas;
        const cv::Rect& caja = cajasIA[p.caja];
        res.cajasConCuello.push_back(caja);
        const CuelloPino& cu = res.cuellos[p.cuello];
        const double w = std::max(1, cu.arriba.width);
        rAncho.push_back(caja.width / w);
        rAlto.push_back(caja.height / w);
        rBase.push_back((caja.y + caja.height - cu.arriba.y) / w);
        anchosCuello.push_back(w);
        yMin = std::min(yMin, cu.arriba.y);
        yMax = std::max(yMax, cu.arriba.y);
    }
    auto mediana = [](std::vector<double> v, double porDefecto) {
        if (v.empty()) return porDefecto;
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return v[v.size() / 2];
    };
    const double kAncho = mediana(rAncho, franjas::CAJA_ANCHO);
    const double kAlto = mediana(rAlto, franjas::CAJA_ALTO);
    const double kBase = mediana(rBase, franjas::CAJA_BASE);

    // Cuellos sin caja: pinos que la IA no vio (tapados o perdidos en el azul).
    // Solo con referencia: al menos MIN_CONFIRMADOS cuellos dentro de cajas
    // de la IA. El cuello nuevo tiene que estar en la franja de alturas de
    // esos cuellos (los cuellos del rack van a la misma altura, +-1.5 anchos)
    // y ser de un ancho parecido: los reflejos del piso y del pino 1 quedan fuera.
    if (res.confirmadas < franjas::MIN_CONFIRMADOS) return res;
    const double anchoMed = mediana(anchosCuello, 0.0);
    int total = (int)cajasIA.size();
    std::vector<int> libres;
    for (int k = 0; k < (int)res.cuellos.size(); ++k)
        if (!cuelloUsado[k]) libres.push_back(k);
    // Primero los mas anchos (mas cerca de la camara, mas fiables).
    std::sort(libres.begin(), libres.end(), [&](int a, int b) {
        return res.cuellos[a].arriba.width > res.cuellos[b].arriba.width;
    });
    const cv::Rect cuadro(0, 0, bgr.cols, bgr.rows);
    for (int k : libres) {
        if (total >= maxPinos) break;
        const CuelloPino& cu = res.cuellos[k];
        const double w = cu.arriba.width;
        if (w < 0.6 * anchoMed || w > 1.7 * anchoMed) continue;
        if (cu.arriba.y < yMin - 1.5 * anchoMed || cu.arriba.y > yMax + 1.5 * anchoMed) continue;
        const double cx = cu.arriba.x + w * 0.5;
        const int base = (int)std::lround(cu.arriba.y + kBase * w);
        const int alto = (int)std::lround(kAlto * w);
        const int ancho = (int)std::lround(kAncho * w);
        cv::Rect caja((int)std::lround(cx - ancho * 0.5), base - alto, ancho, alto);
        caja &= cuadro;
        if (caja.area() <= 0) continue;
        // Si la IA ya tiene practicamente esa caja, no es un pino nuevo.
        bool repetida = false;
        for (const cv::Rect& c : cajasIA) {
            const double inter = (caja & c).area();
            if (inter / (double)(caja.area() + c.area() - inter) > 0.45) repetida = true;
        }
        if (repetida) continue;
        res.cajasNuevas.push_back(caja);
        ++total;
    }
    return res;
}

#include "vision/preprocesado.h"

#include "configuracion.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

InfoGris analizarGris(const cv::Mat& bgr, bool forzarBlancoYNegro) {
    InfoGris info;
    if (bgr.empty()) return info;

    if (bgr.channels() == 1) {
        info.gris = bgr;
        info.esBlancoYNegro = true;
        info.valida = true;
        return info;
    }
    if (bgr.channels() != 3) return info;

    if (forzarBlancoYNegro) {
        // La camara ya entrega la imagen en blanco y negro: el canal 0 es la
        // luminancia y no hace falta comparar canales.
        cv::extractChannel(bgr, info.gris, 0);
        info.esBlancoYNegro = true;
        info.valida = true;
        return info;
    }

    cv::split(bgr, info.canales);

    // Comprobar si la imagen es monocromatica / blanco y negro
    cv::Mat difRG;
    cv::absdiff(info.canales[2], info.canales[1], difRG);
    double maxDif = 0.0;
    cv::minMaxLoc(difRG, nullptr, &maxDif);
    info.esBlancoYNegro = (maxDif < 5.0);
    if (info.esBlancoYNegro) {
        info.gris = info.canales[0];
    } else {
        // Camara a color (version-5): el detector de barra por movimiento
        // necesita la luminancia. Sin esto recibia una imagen vacia y nunca
        // veia la barra.
        cv::cvtColor(bgr, info.gris, cv::COLOR_BGR2GRAY);
    }
    info.valida = true;
    return info;
}

std::vector<cv::Rect> detectarFranjasCuello(const cv::Mat& bgr) {
    if (bgr.empty()) return {};
    return detectarFranjasCuello(bgr, analizarGris(bgr));
}

std::vector<cv::Rect> detectarFranjasCuello(const cv::Mat& bgr, const InfoGris& info) {
    std::vector<cv::Rect> franjas;
    if (bgr.empty() || !info.valida) return franjas;

    cv::Mat mascara;

    if (!info.esBlancoYNegro) {
        if (info.canales.size() < 3) return franjas;

        // --- Metodo por Color (R - G) ---
        cv::Mat rojo, diferencia, diferenciaUmbral;
        cv::threshold(info.canales[2], rojo, 130, 255, cv::THRESH_BINARY);
        cv::subtract(info.canales[2], info.canales[1], diferencia); // R - G (saturado a 0)
        cv::threshold(diferencia, diferenciaUmbral, 18, 255, cv::THRESH_BINARY);
        cv::bitwise_and(rojo, diferenciaUmbral, mascara);
    } else {
        // --- Metodo para Blanco y Negro (Caso 2: Filtro Morfologico Black-Hat) ---
        // En escala de grises, el pino es blanco brillante y la franja roja es una banda
        // horizontal oscura en el cuello. Black-Hat (Close - Original) realza esas bandas oscuras.
        if (info.gris.empty()) return franjas;
        static const cv::Mat elemFranja =
            cv::getStructuringElement(cv::MORPH_RECT, cv::Size(9, 3));

        cv::Mat blackhat;
        cv::morphologyEx(info.gris, blackhat, cv::MORPH_BLACKHAT, elemFranja);

        // Mascara de brillo: asegurarse de que la franja este sobre el pino iluminado (brillo > 80)
        cv::Mat mascaraBrillo;
        cv::threshold(info.gris, mascaraBrillo, 80, 255, cv::THRESH_BINARY);

        cv::threshold(blackhat, mascara, 16, 255, cv::THRESH_BINARY);
        cv::bitwise_and(mascara, mascaraBrillo, mascara);
    }

    // Unir la franja horizontal y eliminar pixeles aislados
    static const cv::Mat elemCierre =
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(5, 1));
    static const cv::Mat elemApertura =
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 1));
    cv::morphologyEx(mascara, mascara, cv::MORPH_CLOSE, elemCierre);
    cv::morphologyEx(mascara, mascara, cv::MORPH_OPEN, elemApertura);

    std::vector<std::vector<cv::Point>> contornos;
    cv::findContours(mascara, contornos, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    for (const auto& c : contornos) {
        cv::Rect r = cv::boundingRect(c);
        if (r.width < 5 || r.height < 1 || r.height > 24) continue;
        if (r.width < 1.3 * r.height) continue;      // una franja es alargada horizontal
        if (cv::contourArea(c) < 5.0) continue;
        franjas.push_back(r);
    }
    return franjas;
}

bool detectarBarra(const cv::Mat& bgr, cv::Rect& barra) {
    barra = cv::Rect();
    if (bgr.empty()) return false;
    return detectarBarra(bgr, barra, analizarGris(bgr));
}

bool detectarBarra(const cv::Mat& bgr, cv::Rect& barra, const InfoGris& info) {
    barra = cv::Rect();
    if (bgr.empty() || !info.valida) return false;

    std::vector<std::vector<cv::Point>> contornos;

    if (!info.esBlancoYNegro) {
        if (info.canales.size() < 3) return false;

        // --- 1) Rayas magenta/rojas de los bordes de la barra ---
        cv::Mat diferencia, mascara, rojo;
        cv::subtract(info.canales[2], info.canales[1], diferencia); // R - G
        cv::threshold(diferencia, diferencia, 25, 255, cv::THRESH_BINARY);
        cv::threshold(info.canales[2], rojo, 90, 255, cv::THRESH_BINARY);
        cv::bitwise_and(diferencia, rojo, mascara);

        // La raya es larga: se cierra en horizontal
        static const cv::Mat elemRaya =
            cv::getStructuringElement(cv::MORPH_RECT, cv::Size(9, 1));
        cv::morphologyEx(mascara, mascara, cv::MORPH_CLOSE, elemRaya);

        cv::findContours(mascara, contornos, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        const int minAncho = (int)(0.20 * bgr.cols);
        for (const auto& c : contornos) {
            cv::Rect r = cv::boundingRect(c);
            if (r.width < minAncho) continue;   // las franjas del cuello son estrechas
            if (r.height < 2) continue;
            if (r.width < 3 * r.height) continue;   // tiene que ser una linea horizontal
            barra = r;
            return true;
        }

        // --- 2) Cuerpo azul oscuro de la barra ---
        cv::Mat masB, masB2, azul;
        cv::subtract(info.canales[0], info.canales[1], masB);   // B - G
        cv::subtract(info.canales[0], info.canales[2], masB2);  // B - R
        cv::threshold(masB, masB, 35, 255, cv::THRESH_BINARY);
        cv::threshold(masB2, masB2, 35, 255, cv::THRESH_BINARY);
        cv::bitwise_and(masB, masB2, azul);
        static const cv::Mat elemAzul =
            cv::getStructuringElement(cv::MORPH_RECT, cv::Size(11, 3));
        cv::morphologyEx(azul, azul, cv::MORPH_CLOSE, elemAzul);
        cv::findContours(azul, contornos, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        for (const auto& c : contornos) {
            cv::Rect r = cv::boundingRect(c);
            if (r.width < (int)(0.45 * bgr.cols)) continue;   // tiene que cruzar la pista
            if (r.height < 4 || r.height > (int)(0.30 * bgr.rows)) continue;
            if (r.width < 4 * r.height) continue;              // banda plana
            if (r.y < (int)(0.06 * bgr.rows)) continue;         // el foso (arriba) tambien es azul
            barra = r;
            return true;
        }
    } else {
        // --- 3) Barra en blanco y negro (banda oscura horizontal que cruza la pista) ---
        if (info.gris.empty()) return false;
        cv::Mat oscura;
        cv::threshold(info.gris, oscura, 70, 255, cv::THRESH_BINARY_INV);
        static const cv::Mat elemOscura =
            cv::getStructuringElement(cv::MORPH_RECT, cv::Size(15, 3));
        cv::morphologyEx(oscura, oscura, cv::MORPH_CLOSE, elemOscura);
        cv::findContours(oscura, contornos, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        for (const auto& c : contornos) {
            cv::Rect r = cv::boundingRect(c);
            if (r.width < (int)(0.45 * bgr.cols)) continue;   // cruza la pista
            if (r.height < 4 || r.height > (int)(0.30 * bgr.rows)) continue;
            if (r.width < 3.5 * r.height) continue;           // banda plana
            if (r.y < (int)(0.06 * bgr.rows)) continue;        // no es el foso superior
            barra = r;
            return true;
        }
    }
    return false;
}

double limiteBasePino() {
    // Se lee una sola vez. BOLICHEIA_PINO_BASE_MIN permite subir el limite
    // en instalaciones donde la maquina (pinos en el deck) queda mas abajo en
    // la imagen. Con la camara del foso actual: fila trasera real ~0.49-0.54,
    // pinos de la maquina ~0.42 -> se recomienda 0.45.
    static const double limite = [] {
        double v = PINO_BASE_MIN;
        if (const char* t = std::getenv("BOLICHEIA_PINO_BASE_MIN")) {
            char* fin = nullptr;
            const double x = std::strtod(t, &fin);
            if (fin != t && x > 0.0 && x < 0.95) v = x;
        }
        std::cout << "Filtro de pinos: base minima " << v << " del alto del cuadro"
                  << std::endl;
        return v;
    }();
    return limite;
}

bool cajaPinoPlausible(const cv::Rect& caja, int anchoCuadro, int altoCuadro) {
    if (anchoCuadro <= 0 || altoCuadro <= 0) return false;
    if (caja.width <= 0 || caja.height <= 0) return false;
    if (caja.x < 0 || caja.y < 0) return false;

    // Un pino en pie es una caja claramente vertical. Una caja casi cuadrada
    // es un pino tumbado, un reflejo o una deteccion mezclada.
    const double aspecto = caja.height / (double)caja.width;
    if (aspecto < 1.9 || aspecto > 7.0) return false;

    // Limites de tamano relativos al cuadro: ni una mota lejana ni una caja
    // que ocupa media imagen.
    if (caja.width < 0.010 * anchoCuadro || caja.width > 0.22 * anchoCuadro) return false;
    if (caja.height < 0.09 * altoCuadro || caja.height > 0.82 * altoCuadro) return false;

    // El racksetter baja con varios pinos a la vez y la IA los fusiona en
    // una sola caja enorme (hasta 16% del ancho y 80% del alto). Un pino
    // suelto en esta pista nunca pasa de ~11% de ancho y ~58% de alto: si
    // la caja es ancha Y alta a la vez, es una fusion, no un pino.
    if (caja.width > 0.14 * anchoCuadro && caja.height > 0.64 * altoCuadro)
        return false;

    // La base del pino esta en la pista, no en la maquina ni en el fondo.
    // Los pinos de la fila trasera quedan mas arriba en la imagen: en esta
    // pista su base ronda el 41% del alto (p. ej. 444 px sobre 1080). El
    // limite anterior (42%) los descartaba aunque YOLO los viera con 0.8 de
    // confianza. Se deja un margen para el temblor de la caja; por encima
    // del 39% ya es fondo/maquina, no un pino en pie.
    if (caja.y + caja.height < limiteBasePino() * altoCuadro) return false;
    return true;
}

bool cajaBolaPlausible(const cv::Rect& caja, int anchoCuadro, int altoCuadro) {
    if (anchoCuadro <= 0 || altoCuadro <= 0) return false;
    if (caja.width <= 0 || caja.height <= 0) return false;

    const double aspecto = caja.width / (double)caja.height;
    if (aspecto < 0.55 || aspecto > 1.80) return false;
    if (caja.width < 0.008 * anchoCuadro || caja.height < 0.008 * altoCuadro) return false;
    if (caja.width > 0.35 * anchoCuadro || caja.height > 0.55 * altoCuadro) return false;
    return true;
}

cv::Mat prepararParaIA(const cv::Mat& frame, bool& luzAzul, bool luzAzulPista) {
    luzAzul = false;
    if (frame.empty() || frame.channels() != 3) return frame;

    // Grano de la camara: con poca luz el sensor deja un ruido de ~5-6 niveles
    // que titila sobre los pinos del fondo. Un filtro mediano de 3x3 sobre la
    // imagen ya reducida (640x640) quita ese grano sin tocar los bordes del
    // pino: en pruebas con frames reales la confianza de los pinos traseros
    // sube (0.83 -> 0.87) y no se pierde ningun pino.
    cv::Mat limpia;
    cv::medianBlur(frame, limpia, 3);

    // Camara a color con luz azul / luz negra (version-5). El fondo y el piso
    // quedan azul o morado y los pinos cian. En el canal VERDE los pinos
    // brillan (el cian lleva mucho verde) y el fondo azul y el piso morado
    // quedan oscuros: es el "pino blanco sobre fondo oscuro" con el que el
    // modelo funciona. A la IA se le da ese canal en gris con un contraste
    // local suave; la ventana de la camara sigue a color.
    if (!CAMARA_SIEMPRE_BLANCO_Y_NEGRO) {
        bool azul = luzAzulPista;
        if (!azul) {
            const cv::Scalar m = cv::mean(limpia);
            const double rg = (m[1] + m[2]) * 0.5;
            azul = (m[0] > 1.12 * std::max(1.0, rg)) && (m[0] - rg > 6.0);
        }
        if (azul) {
            luzAzul = true;
            cv::Mat verde;
            cv::extractChannel(limpia, verde, 1);
            static cv::Ptr<cv::CLAHE> claheVerde = cv::createCLAHE(2.0, cv::Size(8, 8));
            claheVerde->apply(verde, verde);
            cv::Mat salida;
            cv::cvtColor(verde, salida, cv::COLOR_GRAY2BGR);
            return salida;
        }
    }

    // Pista con luz azul: el fondo queda casi negro y el detector pierde los
    // pinos (sobre todo los de la fila trasera). Con la camara en B/N el
    // tinte no aparece en la imagen, asi que el aviso llega medido sobre el
    // cuadro a color. Se aclaran las sombras con una gamma suave aplicada
    // igual en los tres canales: el fondo recupera detalle sin lavar los
    // pinos blancos (255 sigue en 255).
    if (luzAzulPista) {
        static const cv::Mat lutSombras = [] {
            cv::Mat tabla(1, 256, CV_8U);
            for (int i = 0; i < 256; ++i) {
                tabla.at<uchar>(0, i) =
                    cv::saturate_cast<uchar>(std::pow(i / 255.0, 0.65) * 255.0);
            }
            return tabla;
        }();
        cv::LUT(limpia, lutSombras, limpia);
    }

    cv::Scalar medias = cv::mean(limpia);
    const double b = medias[0], g = medias[1], r = medias[2];
    const double rg = (g + r) * 0.5;
    luzAzul = (b > 1.12 * std::max(1.0, rg)) && (b - rg > 6.0);

    // Sin dominante azul no hay nada mas que corregir: se devuelve la imagen
    // ya limpia del grano.
    if (!luzAzul) return limpia;

    cv::Mat salida = limpia;

    // 1) Balance de blancos "gray world": iguala la media de los 3 canales
    const double objetivo = (b + g + r) / 3.0;
    const double gb = std::clamp(objetivo / std::max(1.0, b), 0.55, 2.50);
    const double gg = std::clamp(objetivo / std::max(1.0, g), 0.55, 2.50);
    const double gr = std::clamp(objetivo / std::max(1.0, r), 0.55, 2.50);

    std::vector<cv::Mat> canales;
    cv::split(salida, canales);
    canales[0].convertTo(canales[0], CV_8U, gb);
    canales[1].convertTo(canales[1], CV_8U, gg);
    canales[2].convertTo(canales[2], CV_8U, gr);
    cv::merge(canales, salida);

    // 2) Quitar el tinte azul residual mezclando parte de la luminancia
    cv::Mat gris, gris3;
    cv::cvtColor(salida, gris, cv::COLOR_BGR2GRAY);
    cv::cvtColor(gris, gris3, cv::COLOR_GRAY2BGR);
    cv::addWeighted(salida, 0.70, gris3, 0.30, 0.0, salida);

    // 3) Contraste local: los pinos blancos resaltan sobre el fondo oscuro
    cv::Mat lab;
    cv::cvtColor(salida, lab, cv::COLOR_BGR2Lab);
    std::vector<cv::Mat> labCanales;
    cv::split(lab, labCanales);
    cv::Ptr<cv::CLAHE> clahe = cv::createCLAHE(3.0, cv::Size(8, 8));
    clahe->apply(labCanales[0], labCanales[0]);
    cv::merge(labCanales, lab);
    cv::cvtColor(lab, salida, cv::COLOR_Lab2BGR);

    return salida;
}

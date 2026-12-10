#include "interfaz/tablero.h"

#include "interfaz/texto.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// Paleta (BGR), la misma familia de azules y verde lima del banner.
const cv::Scalar FONDO(120, 24, 24);
const cv::Scalar CABECERA(208, 46, 44);
const cv::Scalar CABECERA_TABLA(220, 52, 52);
const cv::Scalar FILA_A(150, 30, 30);
const cv::Scalar FILA_B(138, 26, 26);
const cv::Scalar FILA_ACTUAL(228, 62, 62);
const cv::Scalar LINEA(205, 95, 95);
const cv::Scalar TEXTO(255, 255, 255);
const cv::Scalar TEXTO_APAGADO(235, 190, 190);
const cv::Scalar LIMA(0, 251, 161);
const cv::Scalar LIMA_APAGADO(30, 200, 140);
const cv::Scalar CAJA(95, 20, 20);
const cv::Scalar CAJA_BORDE(215, 120, 120);
const cv::Scalar OSCURO(60, 14, 14);
const cv::Scalar NARANJA(0, 140, 255);

const int F_NORMAL = cv::FONT_HERSHEY_SIMPLEX;
const int F_NEGRITA = cv::FONT_HERSHEY_DUPLEX;

int grosorPara(double escala) { return std::max(1, (int)std::lround(escala * 1.6)); }

// Escala para que el texto quepa en ancho x alto.
double escalaQueCabe(const std::string& s, int fuente, int ancho, int alto) {
    int b = 0;
    const cv::Size t = medirTexto(s, fuente, 1.0, 2, &b);
    return std::max(0.2, std::min(ancho / (double)std::max(1, t.width),
                                  alto / (double)std::max(1, t.height)));
}

void textoCentrado(cv::Mat& img, const std::string& s, const cv::Rect& area, int fuente,
                   double escala, const cv::Scalar& color, int grosor) {
    int b = 0;
    const cv::Size t = medirTexto(s, fuente, escala, grosor, &b);
    ponerTexto(img, s, cv::Point(area.x + (area.width - t.width) / 2,
                                 area.y + (area.height + t.height) / 2),
               fuente, escala, color, grosor);
}

// Texto alineado: x es el borde izquierdo (o derecho si derecha = true) y
// yCentro el centro vertical.
int textoEn(cv::Mat& img, const std::string& s, int x, int yCentro, int fuente, double escala,
            const cv::Scalar& color, int grosor, bool derecha = false) {
    int b = 0;
    const cv::Size t = medirTexto(s, fuente, escala, grosor, &b);
    const int xi = derecha ? x - t.width : x;
    ponerTexto(img, s, cv::Point(xi, yCentro + t.height / 2), fuente, escala, color, grosor);
    return t.width;
}

void rellenoTranslucido(cv::Mat& img, const cv::Rect& r, const cv::Scalar& color, double alfa) {
    const cv::Rect rr = r & cv::Rect(0, 0, img.cols, img.rows);
    if (rr.empty()) return;
    cv::Mat zona = img(rr);
    cv::Mat capa(zona.size(), zona.type(), color);
    cv::addWeighted(capa, alfa, zona, 1.0 - alfa, 0.0, zona);
}

std::vector<std::string> simbolos(const std::vector<int>& tiros) {
    std::vector<std::string> out;
    std::string actual;
    for (char c : formatearTiros(tiros)) {
        if (c == ' ') {
            if (!actual.empty()) out.push_back(actual);
            actual.clear();
        } else {
            actual += c;
        }
    }
    if (!actual.empty()) out.push_back(actual);
    return out;
}

// Logo (con alfa si lo tiene) escalado al alto dado, pegado en (x, y).
void pegarLogo(cv::Mat& img, const cv::Mat& logo, int x, int y, int alto, int anchoMax) {
    if (logo.empty() || alto <= 0) return;
    double esc = alto / (double)logo.rows;
    if (logo.cols * esc > anchoMax) esc = anchoMax / (double)logo.cols;
    cv::Mat chico;
    cv::resize(logo, chico, cv::Size(), esc, esc, cv::INTER_AREA);
    const cv::Rect destino = cv::Rect(x, y, chico.cols, chico.rows) &
                             cv::Rect(0, 0, img.cols, img.rows);
    if (destino.empty()) return;
    chico = chico(cv::Rect(0, 0, destino.width, destino.height));
    cv::Mat zona = img(destino);
    if (chico.channels() == 4) {
        std::vector<cv::Mat> canales;
        cv::split(chico, canales);
        cv::Mat color, alfa;
        cv::merge(std::vector<cv::Mat>{canales[0], canales[1], canales[2]}, color);
        canales[3].convertTo(alfa, CV_32F, 1.0 / 255.0);
        cv::Mat alfa3;
        cv::merge(std::vector<cv::Mat>{alfa, alfa, alfa}, alfa3);
        cv::Mat c32, z32;
        color.convertTo(c32, CV_32FC3);
        zona.convertTo(z32, CV_32FC3);
        cv::Mat mezcla = c32.mul(alfa3) + z32.mul(cv::Scalar(1, 1, 1) - alfa3);
        mezcla.convertTo(zona, CV_8UC3);
    } else if (chico.channels() == 3) {
        chico.copyTo(zona);
    }
}

// Color de fondo de la franja segun el aviso.
cv::Scalar colorAviso(AvisoPista::Estado e) {
    switch (e) {
        case AvisoPista::ESPERE: return cv::Scalar(40, 36, 200);
        case AvisoPista::TU_TURNO: return cv::Scalar(52, 150, 36);
        case AvisoPista::TIRO_EN_CURSO: return cv::Scalar(190, 110, 20);
        case AvisoPista::REVISANDO: return cv::Scalar(0, 120, 230);
        case AvisoPista::STRIKE: return cv::Scalar(0, 165, 215);
        case AvisoPista::SPARE: return cv::Scalar(52, 150, 36);
        case AvisoPista::RESULTADO: return cv::Scalar(190, 110, 20);
        case AvisoPista::CONFIRMAR: return cv::Scalar(140, 40, 140);
        default: return CABECERA;
    }
}

// Circulo con "1o", "2o"... junto al total.
void dibujarPuesto(cv::Mat& img, int puesto, cv::Point centro, int radio, bool apagado) {
    const cv::Scalar borde = apagado ? LIMA_APAGADO : LIMA;
    const int g = std::max(2, radio / 9);
    if (puesto == 1) cv::circle(img, centro, radio, LIMA, cv::FILLED, cv::LINE_AA);
    else cv::circle(img, centro, radio, borde, g, cv::LINE_AA);
    const cv::Scalar color = (puesto == 1) ? OSCURO : borde;
    const std::string n = std::to_string(puesto);
    const double esc = escalaQueCabe(n, F_NEGRITA, (int)(radio * 0.75), (int)(radio * 0.8));
    const int gt = grosorPara(esc);
    int b = 0;
    const cv::Size t = medirTexto(n, F_NEGRITA, esc, gt, &b);
    const int r0 = std::max(2, radio / 6);   // circulito del "o" volado
    const int xi = centro.x - (t.width + r0 * 2 + 2) / 2;
    ponerTexto(img, n, cv::Point(xi, centro.y + t.height / 2), F_NEGRITA, esc, color, gt);
    cv::circle(img, cv::Point(xi + t.width + r0 + 2, centro.y - t.height / 2 + r0), r0, color,
               std::max(1, gt / 2), cv::LINE_AA);
}

// Triangulo de pinos visto desde el jugador, numerado como la placa del
// foso: 7 8 9 10 arriba, 4 5 6, 2 3 y el 1 al frente. En pie = circulo rojo
// relleno con el numero en blanco (como la placa); caido = solo el contorno.
const cv::Scalar ROJO_PINO(80, 70, 200);

void dibujarDiagrama(cv::Mat& img, const DatosTablero& d, cv::Point centro, int radio) {
    const int dx = (int)std::lround(radio * 2.6);
    const int dy = (int)std::lround(radio * 2.3);
    const int filas[4][4] = {{7, 8, 9, 10}, {4, 5, 6, 0}, {2, 3, 0, 0}, {1, 0, 0, 0}};
    const int tam[4] = {4, 3, 2, 1};
    const int y0 = centro.y - (int)std::lround(1.5 * dy);
    const int g = std::max(2, radio / 5);
    // Misma escala para todos los numeros: la que hace caber "10".
    const double eNum = escalaQueCabe("10", F_NEGRITA, (int)std::lround(radio * 1.3),
                                      (int)std::lround(radio * 0.9));
    const int gNum = std::max(1, (int)std::lround(eNum * 1.5));
    for (int f = 0; f < 4; ++f) {
        const int y = y0 + f * dy;
        const int xIni = centro.x - (tam[f] - 1) * dx / 2;
        for (int k = 0; k < tam[f]; ++k) {
            const int pino = filas[f][k];
            const cv::Point c(xIni + k * dx, y);
            const int est = d.mapaListo ? d.pinos[pino - 1] : -1;
            cv::Scalar colorNum = TEXTO;
            if (est == 1) {
                cv::circle(img, c, radio, ROJO_PINO, cv::FILLED, cv::LINE_AA);
                cv::circle(img, c, radio, TEXTO, std::max(1, g / 2), cv::LINE_AA);
            } else if (est == 0) {
                cv::circle(img, c, radio, OSCURO, cv::FILLED, cv::LINE_AA);
                cv::circle(img, c, radio, LINEA, std::max(1, g / 2), cv::LINE_AA);
                colorNum = LINEA;
            } else {
                cv::circle(img, c, radio, TEXTO_APAGADO, std::max(1, g / 2), cv::LINE_AA);
                colorNum = TEXTO_APAGADO;
            }
            const cv::Rect area(c.x - radio, c.y - radio, radio * 2, radio * 2);
            textoCentrado(img, std::to_string(pino), area, F_NEGRITA, eNum, colorNum, gNum);
        }
    }
}

const char* DIAS[7] = {"Domingo", "Lunes", "Martes", "Miercoles", "Jueves", "Viernes", "Sabado"};
const char* MESES[12] = {"ene", "feb", "mar", "abr", "may", "jun",
                         "jul", "ago", "sep", "oct", "nov", "dic"};

std::tm horaLocal(std::time_t t) {
    std::tm r{};
#ifdef _WIN32
    localtime_s(&r, &t);
#else
    localtime_r(&t, &r);
#endif
    return r;
}

} // namespace

std::vector<int> posicionesPorTotal(const BowlingGame& juego) {
    const auto& js = juego.jugadores();
    std::vector<int> res(js.size(), 1);
    for (size_t a = 0; a < js.size(); ++a)
        for (size_t b = 0; b < js.size(); ++b)
            if (js[b].total() > js[a].total()) ++res[a];
    return res;
}

std::string textoHora(const std::tm& t) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
    return buf;
}

std::string textoFecha(const std::tm& t) {
    return std::string(DIAS[(t.tm_wday % 7 + 7) % 7]) + " " + std::to_string(t.tm_mday) + " " +
           MESES[(t.tm_mon % 12 + 12) % 12];
}

void dibujarTablero(cv::Mat& lienzo, const BowlingGame& juego, const DatosTablero& d,
                    const cv::Mat& logo) {
    if (lienzo.empty()) return;
    const int W = lienzo.cols, H = lienzo.rows;
    // Unidad de diseno. Con el tablero a media pantalla (dos pistas) la
    // ventana es angosta: se diseña sobre 1200 de ancho para que los textos
    // no queden diminutos.
    const bool angosto = W < H * 1.3;
    const double u = std::min(W / (angosto ? 1200.0 : 1920.0), H / 1080.0);
    auto px = [u](double v) { return std::max(1, (int)std::lround(v * u)); };
    lienzo.setTo(FONDO);

    // ---------------- Encabezado: logo + hora y fecha ----------------
    const int altoCab = px(112);
    // El resto del encabezado toma el color del borde derecho del logo, para
    // que no se note donde termina la imagen.
    cv::Scalar fondoCab = CABECERA;
    if (!logo.empty() && logo.channels() >= 3) {
        const cv::Scalar m = cv::mean(logo(cv::Rect(logo.cols - std::min(logo.cols, 40), 0,
                                                    std::min(logo.cols, 40), logo.rows)));
        fondoCab = cv::Scalar(m[0], m[1], m[2]);
    }
    cv::rectangle(lienzo, cv::Rect(0, 0, W, altoCab), fondoCab, cv::FILLED);
    const double fraccionLogo = d.nombrePista.empty() ? 0.62 : 0.40;
    pegarLogo(lienzo, logo, 0, 0, altoCab, (int)(W * fraccionLogo));
    if (!logo.empty()) {
        // Degradado en el borde derecho del logo hacia el color del encabezado.
        const double esc = std::min(altoCab / (double)logo.rows, W * fraccionLogo / logo.cols);
        const int fin = std::min(W, (int)std::lround(logo.cols * esc));
        const int ancho = std::min(fin, px(160));
        for (int x = fin - ancho; x < fin; ++x) {
            const double a = (x - (fin - ancho) + 1) / (double)ancho;
            cv::Mat col = lienzo(cv::Rect(x, 0, 1, altoCab));
            cv::Mat capa(col.size(), col.type(), fondoCab);
            cv::addWeighted(capa, a, col, 1.0 - a, 0.0, col);
        }
    }
    cv::line(lienzo, cv::Point(0, altoCab), cv::Point(W, altoCab), LIMA, px(4));

    const std::tm t = horaLocal(d.ahora ? d.ahora : std::time(nullptr));
    {
        const std::string hora = textoHora(t), fecha = textoFecha(t);
        const double eH = escalaQueCabe(hora, F_NEGRITA, px(400), px(46));
        const double eF = escalaQueCabe(fecha, F_NORMAL, px(400), px(24));
        textoEn(lienzo, hora, W - px(36), px(40), F_NEGRITA, eH, TEXTO, grosorPara(eH), true);
        textoEn(lienzo, fecha, W - px(36), px(86), F_NORMAL, eF, TEXTO_APAGADO, grosorPara(eF),
                true);
    }

    // Nombre de la pista (dos pistas): entre el logo y el reloj. Debajo,
    // "TECLADO" en verde si esta pista recibe las teclas (TAB cambia).
    if (!d.nombrePista.empty()) {
        int finLogo = 0;
        if (!logo.empty())
            finLogo = std::min(W, (int)std::lround(
                                      logo.cols * std::min(altoCab / (double)logo.rows,
                                                           W * fraccionLogo / logo.cols)));
        const cv::Rect zona(finLogo + px(10), 0, std::max(px(60), W - px(290) - finLogo - px(10)),
                            altoCab);
        const bool conTeclado = d.teclado == 1;
        const cv::Rect zNombre(zona.x, px(8), zona.width, px(62));
        const double eNm = escalaQueCabe(d.nombrePista, F_NEGRITA, (int)(zNombre.width * 0.95),
                                         (int)(zNombre.height * 0.62));
        textoCentrado(lienzo, d.nombrePista, zNombre, F_NEGRITA, eNm, conTeclado ? LIMA : TEXTO,
                      grosorPara(eNm) + 1);
        if (conTeclado) {
            const std::string tk = "TECLADO";
            const double e = escalaQueCabe(tk, F_NEGRITA, px(150), px(20));
            int base = 0;
            const cv::Size ts = medirTexto(tk, F_NEGRITA, e, grosorPara(e), &base);
            const cv::Rect pill(zona.x + (zona.width - ts.width) / 2 - px(14), px(74),
                                ts.width + px(28), px(30));
            cv::rectangle(lienzo, pill, cv::Scalar(60, 190, 40), cv::FILLED);
            textoCentrado(lienzo, tk, pill, F_NEGRITA, e, TEXTO, grosorPara(e));
        }
    }

    // ---------------- Franja de aviso + Frame / Tiro ----------------
    const int m = px(16);
    const cv::Rect franja(m, altoCab + px(16), W - 2 * m, px(80));
    cv::rectangle(lienzo, franja, colorAviso(d.aviso.estado), cv::FILLED);
    {
        const int yc = franja.y + franja.height / 2;
        std::string principal;
        if (d.aviso.estado != AvisoPista::NINGUNO && !d.aviso.texto.empty()) {
            principal = d.aviso.texto;
        } else if (juego.juegoTerminado()) {
            principal = "PARTIDA TERMINADA  (R para reiniciar)";
        } else {
            principal = "TURNO: " + mayusculasEs(juego.jugadorActual().nombre);
        }
        std::string derecha;
        if (!juego.juegoTerminado()) {
            const Jugador& ja = juego.jugadorActual();
            if (ja.frameActual() >= 0)
                derecha = "Frame " + std::to_string(ja.frameActual() + 1) + "  -  Tiro " +
                          std::to_string(ja.numeroTiro());
        }
        const double eD = derecha.empty() ? 0.0
                                          : escalaQueCabe(derecha, F_NEGRITA, px(420), px(36));
        int anchoDer = 0;
        if (!derecha.empty())
            anchoDer = textoEn(lienzo, derecha, franja.x + franja.width - px(28), yc, F_NEGRITA,
                               eD, TEXTO, grosorPara(eD), true);
        cv::circle(lienzo, cv::Point(franja.x + px(40), yc), px(12), LIMA, cv::FILLED,
                   cv::LINE_AA);
        const int xTxt = franja.x + px(74);
        const int anchoTxt = franja.width - px(74) - anchoDer - px(60);
        const double eP = escalaQueCabe(principal, F_NEGRITA, anchoTxt, px(40));
        textoEn(lienzo, principal, xTxt, yc, F_NEGRITA, eP, TEXTO, grosorPara(eP));
    }

    // ---------------- Pie: diagrama de pinos ----------------
    const int altoPie = px(juego.jugadores().size() > 5 ? 135 : 170);
    const cv::Rect pie(m, H - m - altoPie, W - 2 * m, altoPie);

    // ---------------- Tabla ----------------
    const int yTabla = franja.y + franja.height + px(16);
    cv::Rect tabla(m, yTabla, W - 2 * m, pie.y - yTabla);
    const auto& js = juego.jugadores();
    const int nFilas = std::max(1, (int)js.size());
    const int actual = juego.juegoTerminado() ? -1 : juego.indiceJugadorActual();
    const int altoEnc = px(60);
    const double pesoActual = 1.4;
    const double totalPeso = nFilas + ((actual >= 0) ? pesoActual - 1.0 : 0.0);
    double altoUnidad = (tabla.height - altoEnc) / totalPeso;
    // Con 1-3 jugadores las filas no crecen mas que con 4: la tabla se
    // achica y queda centrada en el espacio libre.
    {
        const double pesoCuatro = 4 + ((actual >= 0) ? pesoActual - 1.0 : 0.0);
        const double maxUnidad = (tabla.height - altoEnc) / pesoCuatro;
        if (altoUnidad > maxUnidad) {
            altoUnidad = maxUnidad;
            const int altoNuevo = altoEnc + (int)std::lround(altoUnidad * totalPeso);
            tabla.y += (tabla.height - altoNuevo) / 2;
            tabla.height = altoNuevo;
        }
    }

    const int anchoNom = (int)std::lround(tabla.width * 0.16);
    const int anchoTot = (int)std::lround(tabla.width * 0.10);
    const double anchoFrame = (tabla.width - anchoNom - anchoTot) / 10.0;
    auto xFrame = [&](int fi) { return tabla.x + anchoNom + (int)std::lround(fi * anchoFrame); };
    const int xTot = xFrame(10);

    // Encabezado de la tabla
    cv::rectangle(lienzo, cv::Rect(tabla.x, tabla.y, tabla.width, altoEnc), CABECERA_TABLA,
                  cv::FILLED);
    {
        const double e = escalaQueCabe("JUGADOR", F_NEGRITA, (int)(anchoNom * 0.7), px(26));
        const int g = grosorPara(e);
        textoCentrado(lienzo, "JUGADOR", cv::Rect(tabla.x, tabla.y, anchoNom, altoEnc), F_NEGRITA,
                      e, TEXTO, g);
        for (int fi = 0; fi < 10; ++fi)
            textoCentrado(lienzo, std::to_string(fi + 1),
                          cv::Rect(xFrame(fi), tabla.y, xFrame(fi + 1) - xFrame(fi), altoEnc),
                          F_NEGRITA, e, TEXTO_APAGADO, g);
        textoCentrado(lienzo, "TOTAL", cv::Rect(xTot, tabla.y, anchoTot, altoEnc), F_NEGRITA, e,
                      TEXTO, g);
    }
    cv::line(lienzo, cv::Point(tabla.x, tabla.y + altoEnc),
             cv::Point(tabla.x + tabla.width, tabla.y + altoEnc), LIMA, px(4));

    const std::vector<int> puestos = posicionesPorTotal(juego);
    double yAcum = tabla.y + altoEnc;
    for (int row = 0; row < (int)js.size(); ++row) {
        const bool esActual = row == actual;
        const double altoF = altoUnidad * (esActual ? pesoActual : 1.0);
        const int y = (int)std::lround(yAcum);
        const int h = (int)std::lround(yAcum + altoF) - y;
        yAcum += altoF;
        const cv::Rect fila(tabla.x, y, tabla.width, h);
        cv::rectangle(lienzo, fila, esActual ? FILA_ACTUAL : (row % 2 ? FILA_B : FILA_A),
                      cv::FILLED);
        const cv::Scalar cTexto = esActual ? TEXTO : TEXTO_APAGADO;
        const cv::Scalar cLima = esActual ? LIMA : LIMA_APAGADO;
        // Unidad de la fila: las filas normales miden ~altoUnidad.
        const double hu = std::min(altoUnidad, (double)px(140));

        // Nombre (y "EN TURNO")
        const Jugador& j = js[row];
        if (esActual) {
            cv::rectangle(lienzo, cv::Rect(tabla.x, y, px(10), h), LIMA, cv::FILLED);
            const double eN = escalaQueCabe(j.nombre, F_NEGRITA, anchoNom - px(50), (int)(hu * 0.40));
            textoEn(lienzo, j.nombre, tabla.x + px(32), y + (int)(h * 0.42), F_NEGRITA, eN, LIMA,
                    grosorPara(eN));
            const double eT = escalaQueCabe("EN TURNO", F_NEGRITA, anchoNom - px(60), (int)(hu * 0.16));
            textoEn(lienzo, "EN TURNO", tabla.x + px(34), y + (int)(h * 0.72), F_NEGRITA, eT,
                    TEXTO, grosorPara(eT));
        } else {
            const double eN = escalaQueCabe(j.nombre, F_NORMAL, anchoNom - px(50), (int)(hu * 0.30));
            textoEn(lienzo, j.nombre, tabla.x + px(28), y + h / 2, F_NORMAL, eN, cTexto,
                    grosorPara(eN));
        }

        // Frames: cajitas arriba, acumulado abajo
        const auto scores = j.calcularPuntuacion();
        const int fActual = j.frameActual();
        for (int fi = 0; fi < 10; ++fi) {
            const int x = xFrame(fi), w = xFrame(fi + 1) - x;
            const int numCajas = (fi == 9) ? 3 : 2;
            const int cajaH = (int)std::lround(std::min(hu * 0.30, w * 0.26));
            const int cajaW = (fi == 9) ? (int)(w * 0.27) : (int)std::min(w * 0.29, cajaH * 1.15);
            const int gap = px(2);
            const int grupo = numCajas * cajaW + (numCajas - 1) * gap;
            const int xC = (fi == 9) ? x + (w - grupo) / 2 : x + w - grupo - (int)(w * 0.08);
            const int yC = y + (int)(hu * 0.10);
            const std::vector<std::string> sim = simbolos(j.frames[fi]);
            for (int c = 0; c < numCajas; ++c) {
                const cv::Rect caja(xC + c * (cajaW + gap), yC, cajaW, cajaH);
                const bool strike = c < (int)sim.size() && sim[c] == "X";
                cv::rectangle(lienzo, caja, strike ? cLima : CAJA, cv::FILLED);
                cv::rectangle(lienzo, caja, CAJA_BORDE, std::max(1, px(1)));
                if (c < (int)sim.size()) {
                    const double eS = escalaQueCabe("0", F_NEGRITA, (int)(cajaW * 0.55),
                                                    (int)(cajaH * 0.55));
                    textoCentrado(lienzo, sim[c], caja, F_NEGRITA, eS, strike ? OSCURO : cLima,
                                  grosorPara(eS));
                }
            }
            if (scores[fi] >= 0) {
                const int yS = yC + cajaH;
                const cv::Rect area(x, yS, w, y + h - yS);
                const double eS = escalaQueCabe(
                    "000", F_NEGRITA, (int)(w * 0.62),
                    (int)std::min(area.height * 0.55, hu * (esActual ? 0.30 : 0.27)));
                textoCentrado(lienzo, std::to_string(scores[fi]), area, F_NEGRITA, eS, cTexto,
                              grosorPara(eS));
            }
            cv::line(lienzo, cv::Point(x, y), cv::Point(x, y + h), LINEA, std::max(1, px(1)));
            if (esActual && fi == fActual) {
                const cv::Rect r(x + px(3), y + px(3), w - px(6), h - px(6));
                if (d.revisando) {
                    rellenoTranslucido(lienzo, r, NARANJA, 0.35);
                    cv::rectangle(lienzo, r, NARANJA, px(5));
                } else {
                    cv::rectangle(lienzo, r, LIMA, px(4));
                }
            }
        }

        // Total con su puesto
        cv::line(lienzo, cv::Point(xTot, y), cv::Point(xTot, y + h), LINEA, std::max(1, px(1)));
        const int radio = (int)std::lround(std::min(hu * 0.24, anchoTot * 0.15));
        dibujarPuesto(lienzo, puestos[row], cv::Point(xTot + (int)(anchoTot * 0.24), y + h / 2),
                      radio, !esActual);
        const std::string tot = std::to_string(j.total());
        const double eT = escalaQueCabe("000", F_NEGRITA, (int)(anchoTot * 0.50),
                                        (int)(hu * (esActual ? 0.42 : 0.34)));
        textoEn(lienzo, tot, xTot + anchoTot - px(18), y + h / 2, F_NEGRITA, eT, cLima,
                grosorPara(eT) + 1, true);

        cv::line(lienzo, cv::Point(tabla.x, y + h), cv::Point(tabla.x + tabla.width, y + h),
                 LINEA, std::max(1, px(1)));
    }
    cv::line(lienzo, cv::Point(xFrame(0), tabla.y), cv::Point(xFrame(0), tabla.y + altoEnc),
             LINEA, std::max(1, px(1)));
    cv::rectangle(lienzo, tabla, LINEA, px(2));

    // ---------------- Pie: cayeron / diagrama / en pie ----------------
    cv::rectangle(lienzo, pie, CABECERA_TABLA, cv::FILLED);
    cv::rectangle(lienzo, pie, LINEA, px(2));
    {
        // El triangulo (8.9 radios de alto) ocupa casi todo el pie.
        const int radio = std::max(px(12), std::min(px(19), (int)(pie.height / 10.5)));
        const cv::Point centro(W / 2, pie.y + pie.height / 2);
        dibujarDiagrama(lienzo, d, centro, radio);
        const int yc = centro.y + px(14);
        const int bordeDiag = (int)std::lround(radio * 2.6 * 1.5 + radio) + px(50);

        const std::string nCay = d.ultimoTiro >= 0 ? std::to_string(d.ultimoTiro) : "-";
        const double eN = escalaQueCabe("10", F_NEGRITA, px(90), px(54));
        const double eL = escalaQueCabe("cayeron", F_NORMAL, px(140), px(24));
        const int wN = textoEn(lienzo, nCay, centro.x - bordeDiag, yc, F_NEGRITA, eN, LIMA,
                               grosorPara(eN) + 1, true);
        textoEn(lienzo, "cayeron", centro.x - bordeDiag - wN - px(16), yc, F_NORMAL, eL, TEXTO,
                grosorPara(eL), true);

        const std::string nPie = d.pinosEnPie >= 0 ? std::to_string(d.pinosEnPie) : "-";
        const int wP = textoEn(lienzo, nPie, centro.x + bordeDiag, yc, F_NEGRITA, eN, TEXTO,
                               grosorPara(eN) + 1);
        textoEn(lienzo, d.pinosEnPie == 1 ? "pino en pie" : "pinos en pie",
                centro.x + bordeDiag + wP + px(16), yc, F_NORMAL, eL, TEXTO, grosorPara(eL));
    }

    // Indicador discreto del modo de camara (tecla L), esquina inferior
    // derecha del pie: punto de color + texto pequeno y apagado.
    if (d.modoLuz >= 0) {
        const bool azul = d.modoLuz == 1;
        const std::string t = azul ? "LUZ AZUL" : "LUZ BLANCA";
        const double e = escalaQueCabe(t, F_NORMAL, px(220), px(16));
        const int yInd = pie.y + pie.height - px(16);
        const int w = textoEn(lienzo, t, pie.x + pie.width - px(14), yInd, F_NORMAL, e,
                              TEXTO_APAGADO, std::max(1, grosorPara(e) - 1), true);
        cv::circle(lienzo, cv::Point(pie.x + pie.width - px(14) - w - px(12), yInd), px(5),
                   azul ? cv::Scalar(255, 160, 40) : cv::Scalar(235, 235, 235), cv::FILLED,
                   cv::LINE_AA);
    }

    // Pista con el teclado: marco verde alrededor de todo el tablero.
    if (d.teclado == 1)
        cv::rectangle(lienzo, cv::Rect(0, 0, W, H), cv::Scalar(60, 190, 40), px(10));

    // Menu (p. ej. elegir camara): recuadro al centro con una linea por opcion.
    if (!d.menu.empty()) {
        const int altoLinea = px(52);
        const int n = (int)d.menu.size() + 2;
        cv::Rect caja(W / 14, 0, W - 2 * (W / 14), altoLinea * n + px(30));
        caja.y = std::max(0, (H - caja.height) / 2);
        caja &= cv::Rect(0, 0, W, H);
        rellenoTranslucido(lienzo, caja, cv::Scalar(70, 20, 20), 0.94);
        cv::rectangle(lienzo, caja, LIMA, px(3));
        const double eT = escalaQueCabe(d.tituloMenu, F_NEGRITA, caja.width - px(40), px(32));
        textoEn(lienzo, d.tituloMenu, caja.x + px(20), caja.y + px(15) + altoLinea / 2, F_NEGRITA,
                eT, LIMA, grosorPara(eT));
        for (int i = 0; i < (int)d.menu.size(); ++i) {
            const double e = escalaQueCabe(d.menu[i], F_NORMAL, caja.width - px(60), px(28));
            textoEn(lienzo, d.menu[i], caja.x + px(36), caja.y + px(15) + altoLinea * (i + 1) +
                                                             altoLinea / 2,
                    F_NORMAL, std::min(e, eT), TEXTO, grosorPara(std::min(e, eT)));
        }
        const std::string ayuda = "Numero = elegir    ESC = cancelar";
        const double eA = escalaQueCabe(ayuda, F_NORMAL, caja.width - px(40), px(22));
        textoEn(lienzo, ayuda, caja.x + px(20),
                caja.y + px(15) + altoLinea * (n - 1) + altoLinea / 2, F_NORMAL, eA,
                TEXTO_APAGADO, grosorPara(eA));
    }
}

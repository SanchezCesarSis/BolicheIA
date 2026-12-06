#include "vision/validador_pinos.h"

#include "vision/oclusion.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

int areaDe(const cv::Rect& r) {
    return std::max(0, r.width) * std::max(0, r.height);
}

// Union de dos cajas, usada solo para medir si juntas forman un pino.
cv::Rect unionDe(const cv::Rect& a, const cv::Rect& b) {
    const int x1 = std::min(a.x, b.x);
    const int y1 = std::min(a.y, b.y);
    const int x2 = std::max(a.x + a.width, b.x + b.width);
    const int y2 = std::max(a.y + a.height, b.y + b.height);
    return cv::Rect(x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1));
}

} // namespace

int ValidadorPinos::actualizar(const std::vector<cv::Rect>& detecciones, int64_t ahoraMs,
                               bool pausar) {
    // ------------------------------------------------------------------
    // Deduplicacion del cuadro: YOLO a veces parte un pino en dos cajas
    // (mitad superior + mitad inferior, o una caja dentro de la otra). Si
    // se dejan pasar las dos, cada una crea su propio candidato y el mismo
    // pino termina contado dos veces. Se conserva la caja de mayor area.
    // ------------------------------------------------------------------
    std::vector<cv::Rect> cajas;
    cajas.reserve(detecciones.size());
    for (const cv::Rect& d : detecciones) {
        if (d.width <= 0 || d.height <= 0) continue;
        bool repetida = false;
        for (cv::Rect& c : cajas) {
            if (!mismoPino(c, d)) continue;
            if (areaDe(d) > areaDe(c)) c = d;
            repetida = true;
            break;
        }
        if (!repetida) cajas.push_back(d);
    }
    // Una caja grande puede hacer de puente entre dos fragmentos: se repite
    // la fusion hasta que no queden pares del mismo pino.
    bool fusionCuadro = true;
    while (fusionCuadro) {
        fusionCuadro = false;
        for (size_t i = 0; i < cajas.size() && !fusionCuadro; ++i) {
            for (size_t j = i + 1; j < cajas.size(); ++j) {
                if (!mismoPino(cajas[i], cajas[j])) continue;
                if (areaDe(cajas[j]) > areaDe(cajas[i])) cajas[i] = cajas[j];
                cajas.erase(cajas.begin() + (std::ptrdiff_t)j);
                fusionCuadro = true;
                break;
            }
        }
    }

    // Asociacion global: se empareja cada pino conocido con la deteccion
    // mas cercana (o con mas solape). Antes se exigia un radio muy corto
    // (0.6 * el lado menor) y con el temblor normal de la caja cada cuadro
    // se creaba un candidato nuevo: la validacion nunca llegaba a 1 s.
    struct Par { double puntaje; int pino; int det; };
    std::vector<Par> pares;
    for (size_t pi = 0; pi < pines_.size(); ++pi) {
        const Pino& p = pines_[pi];
        const double limite =
            std::max(20.0, 0.62 * (double)std::max(p.box.width, p.box.height));
        for (size_t di = 0; di < cajas.size(); ++di) {
            const double dist = cv::norm(centro(p.box) - centro(cajas[di]));
            const double solape = iou(p.box, cajas[di]);
            if (solape >= 0.10 || dist <= limite || mismoPino(p.box, cajas[di]))
                pares.push_back({dist - 300.0 * solape, (int)pi, (int)di});
        }
    }
    std::sort(pares.begin(), pares.end(),
              [](const Par& a, const Par& b) { return a.puntaje < b.puntaje; });

    std::vector<bool> pinoUsado(pines_.size(), false);
    std::vector<bool> detUsada(cajas.size(), false);
    for (const Par& par : pares) {
        if (pinoUsado[par.pino] || detUsada[par.det]) continue;
        pinoUsado[par.pino] = true;
        detUsada[par.det] = true;
        Pino& p = pines_[par.pino];
        sumarPresencia(p, ahoraMs);
        p.box = cajas[par.det];
        p.ultimaVistaIAms = ahoraMs;
        p.tapado = false;
        medirSubida(p);
        ultimaVistaGlobalMs_ = ahoraMs;
    }

    for (size_t pi = 0; pi < pines_.size(); ++pi) {
        if (pinoUsado[pi]) continue;
        Pino& p = pines_[pi];
        // La barra tapa los pinos ya validados: no se descartan mientras
        // esta bajada.
        if (pausar && p.confirmado) {
            p.ultimaVezMs = ahoraMs;
            continue;
        }
        // Memoria del pino tapado (version-5): un pino confirmado que deja de
        // verse mientras el pino de enfrente sigue en pie y visible se da
        // por parado (el 5 detras del 1, el 8 detras del 2). Solo se suelta
        // cuando el de enfrente cae o se va; si despues ya no aparece, cae.
        p.tapado = false;
        if (!p.confirmado) continue;
        for (size_t fi = 0; fi < pines_.size(); ++fi) {
            if (fi == pi || !pinoUsado[fi] || !pines_[fi].confirmado) continue;
            if (!pinoDetrasDe(p.box, pines_[fi].box)) continue;
            p.tapado = true;
            p.ultimaVezMs = ahoraMs;
            p.ultimaVistaIAms = ahoraMs;
            // Si el deck sube al de enfrente, el de atras va con el.
            p.subiendo = pines_[fi].subiendo;
            break;
        }
    }

    for (Pino& p : pines_)
        p.progreso = p.confirmado ? 1.0f
                    : std::min(1.0f, (float)p.vistoMs / (float)MS_VALIDACION);

    // Descartar los que llevan demasiado tiempo sin verse
    pines_.erase(std::remove_if(pines_.begin(), pines_.end(),
        [&](const Pino& p) {
            const int64_t sinVer = ahoraMs - p.ultimaVezMs;
            return sinVer > (p.confirmado ? MS_PERDIDA : MS_PERDIDA_CANDIDATO);
        }), pines_.end());

    // Candidatos nuevos. Con la barra bajada no se crean: lo que se ve son
    // trozos de pinos ya conocidos (la barredora tapa la parte de abajo) y
    // esos trozos generaban un segundo candidato para el mismo pino.
    if (!pausar) {
        for (size_t i = 0; i < cajas.size(); i++) {
            if (detUsada[i]) continue;
            bool duplicado = false;
            for (const Pino& p : pines_) {
                if (mismoPino(p.box, cajas[i])) { duplicado = true; break; }
            }
            if (duplicado) continue;
            if ((int)pines_.size() >= MAX_PINOS) break;   // ya estan los 10
            Pino nuevo;
            nuevo.box = cajas[i];
            nuevo.primeraVezMs = nuevo.ultimaVezMs = ahoraMs;
            nuevo.ultimaVistaIAms = ahoraMs;
            medirSubida(nuevo);
            pines_.push_back(nuevo);
        }
    }

    // ------------------------------------------------------------------
    // Fusion de registros que son el mismo pino fisico. Puede ocurrir que
    // dos fragmentos se hayan validado por separado antes de que sus cajas
    // se solapen; al fusionarlos el conteo baja inmediatamente en vez de
    // esperar 1.3 s a que expire el duplicado.
    // ------------------------------------------------------------------
    bool fusionado = true;
    while (fusionado) {
        fusionado = false;
        for (size_t i = 0; i < pines_.size() && !fusionado; ++i) {
            for (size_t j = i + 1; j < pines_.size(); ++j) {
                if (!mismoPino(pines_[i].box, pines_[j].box)) continue;

                const Pino& a = pines_[i];
                const Pino& b = pines_[j];
                Pino f = (areaDe(a.box) >= areaDe(b.box)) ? a : b;
                f.confirmado = a.confirmado || b.confirmado;
                f.primeraVezMs = std::min(a.primeraVezMs, b.primeraVezMs);
                f.ultimaVezMs = std::max(a.ultimaVezMs, b.ultimaVezMs);
                f.ultimaVistaIAms = std::max(a.ultimaVistaIAms, b.ultimaVistaIAms);
                f.vistoMs = std::max(a.vistoMs, b.vistoMs);
                if (f.confirmado) f.vistoMs = std::max(f.vistoMs, MS_VALIDACION);
                f.progreso = f.confirmado
                                 ? 1.0f
                                 : std::min(1.0f, (float)f.vistoMs / (float)MS_VALIDACION);

                pines_[i] = f;
                pines_.erase(pines_.begin() + (std::ptrdiff_t)j);
                fusionado = true;
                break;
            }
        }
    }

    for (Pino& p : pines_)
        p.progreso = p.confirmado ? 1.0f
                    : std::min(1.0f, (float)p.vistoMs / (float)MS_VALIDACION);

    return enPie();
}

int ValidadorPinos::enPie() const {
    int n = 0;
    for (const Pino& p : pines_) if (p.confirmado) ++n;
    return std::min(n, MAX_PINOS);
}

int ValidadorPinos::validando() const {
    int n = 0;
    for (const Pino& p : pines_) if (!p.confirmado) ++n;
    return n;
}

int ValidadorPinos::enPieRecientes(int64_t ahoraMs, int64_t ventanaMs) const {
    int n = 0;
    for (const Pino& p : pines_)
        if (p.confirmado && p.ultimaVistaIAms > 0 &&
            (ahoraMs - p.ultimaVistaIAms) <= ventanaMs) ++n;
    return std::min(n, MAX_PINOS);
}

int ValidadorPinos::enPieRecientesTiro(int64_t ahoraMs) const {
    return enPieRecientes(ahoraMs, MS_CAIDA_TIRO);
}

int ValidadorPinos::levantadosPorMaquina(int64_t ahoraMs) const {
    std::vector<int64_t> tiempos;
    for (const Pino& p : pines_) {
        if (!p.confirmado || !p.subiendo || p.ultimaVistaIAms <= 0) continue;
        const int64_t sinVer = ahoraMs - p.ultimaVistaIAms;
        if (sinVer > MS_CAIDA_TIRO && sinVer <= MS_PERDIDA) tiempos.push_back(p.ultimaVistaIAms);
    }
    if (tiempos.size() < 2) return 0;
    std::sort(tiempos.begin(), tiempos.end());
    // Grupo mas grande que desaparecio "casi en el mismo cuadro".
    int mejor = 0;
    size_t ini = 0;
    for (size_t fin = 0; fin < tiempos.size(); ++fin) {
        while (tiempos[fin] - tiempos[ini] > MS_LEVANTADOS_JUNTOS) ++ini;
        mejor = std::max(mejor, (int)(fin - ini + 1));
    }
    return mejor >= 2 ? std::min(mejor, MAX_PINOS) : 0;
}

int64_t ValidadorPinos::ultimaVistaMs() const {
    int64_t t = ultimaVistaGlobalMs_;
    for (const Pino& p : pines_) t = std::max(t, p.ultimaVistaIAms);
    return t;
}

cv::Point2f ValidadorPinos::centro(const cv::Rect& r) {
    return cv::Point2f(r.x + r.width * 0.5f, r.y + r.height * 0.5f);
}

double ValidadorPinos::iou(const cv::Rect& a, const cv::Rect& b) {
    const int x1 = std::max(a.x, b.x);
    const int y1 = std::max(a.y, b.y);
    const int x2 = std::min(a.x + a.width, b.x + b.width);
    const int y2 = std::min(a.y + a.height, b.y + b.height);
    if (x2 <= x1 || y2 <= y1) return 0.0;
    const double inter = (double)(x2 - x1) * (double)(y2 - y1);
    const double uni = (double)a.width * a.height + (double)b.width * b.height - inter;
    return uni > 0.0 ? inter / uni : 0.0;
}

double ValidadorPinos::contencion(const cv::Rect& a, const cv::Rect& b) {
    const int x1 = std::max(a.x, b.x);
    const int y1 = std::max(a.y, b.y);
    const int x2 = std::min(a.x + a.width, b.x + b.width);
    const int y2 = std::min(a.y + a.height, b.y + b.height);
    if (x2 <= x1 || y2 <= y1) return 0.0;
    const double inter = (double)(x2 - x1) * (double)(y2 - y1);
    const int menor = std::min(areaDe(a), areaDe(b));
    return menor > 0 ? inter / menor : 0.0;
}

bool ValidadorPinos::mismoPino(const cv::Rect& a, const cv::Rect& b) {
    if (a.width <= 0 || a.height <= 0 || b.width <= 0 || b.height <= 0) return false;

    const int areaA = areaDe(a);
    const int areaB = areaDe(b);
    const double maxW = (double)std::max(a.width, b.width);
    const double maxH = (double)std::max(a.height, b.height);
    const double minW = (double)std::min(a.width, b.width);
    const double minH = (double)std::min(a.height, b.height);
    if (maxW <= 0.0 || maxH <= 0.0) return false;

    const double dx = std::abs(centro(a).x - centro(b).x);
    const double iouVal = iou(a, b);
    if (iouVal >= 0.55) return true;           // practicamente la misma caja
    if (dx > 0.33 * maxW) return false;        // estan uno al lado del otro

    const double cont = contencion(a, b);
    // Una caja dentro de la otra: fragmento superior/central del mismo pino.
    if (cont >= 0.85) return true;

    // Contenida y ademas alineada por arriba: la caja pequena es la parte
    // alta del mismo pino, no un pino mas lejano (que quedaria mas arriba).
    if (cont >= 0.75 && minW >= 0.40 * maxW &&
        std::abs(a.y - b.y) <= 0.25 * maxH) return true;

    // Dos mitades apiladas del mismo pino: anchos y altos parecidos, se
    // tocan o se solapan y su union tiene proporcion de pino. Dos pinos de
    // filas distintas tienen alturas muy diferentes y no entran aqui.
    const int solapeV = std::min(a.y + a.height, b.y + b.height) - std::max(a.y, b.y);
    const bool apiladas = solapeV > 0 || (solapeV <= 0 && -solapeV <= 0.10 * maxH);
    if (minW >= 0.55 * maxW && minH >= 0.60 * maxH && apiladas) {
        const cv::Rect u = unionDe(a, b);
        if (u.width > 0 && u.height > 0) {
            const double aspecto = (double)u.height / (double)u.width;
            if (aspecto >= 2.0 && aspecto <= 5.5) return true;
        }
    }

    return false;
}

void ValidadorPinos::medirSubida(Pino& p) {
    const float base = (float)(p.box.y + p.box.height);
    const float ancho = (float)p.box.width;
    const float alto = (float)p.box.height;
    if (p.baseReposo < 0.0f || p.anchoReposo <= 0.0f || p.altoReposo <= 0.0f) {
        p.baseReposo = base;
        p.anchoReposo = ancho;
        p.altoReposo = alto;
        p.subiendo = false;
        return;
    }
    const float sube = p.baseReposo - base;   // > 0: la base subio en la imagen
    const float razonAncho = ancho / p.anchoReposo;
    const bool derecho = razonAncho >= 0.75f && razonAncho <= 1.33f;
    p.subiendo = derecho && sube >= std::max(4.0f, (float)FRAC_SUBIDA * p.altoReposo);

    // Quieto: el reposo sigue el temblor normal de la caja. Mientras se mueve
    // se congela, asi una subida lenta tambien se acumula.
    if (!p.subiendo && std::abs(sube) < 0.03f * p.altoReposo &&
        razonAncho >= 0.9f && razonAncho <= 1.1f) {
        const float a = 0.2f;
        p.baseReposo += a * (base - p.baseReposo);
        p.anchoReposo += a * (ancho - p.anchoReposo);
        p.altoReposo += a * (alto - p.altoReposo);
    }
}

void ValidadorPinos::sumarPresencia(Pino& p, int64_t ahoraMs) {
    const int64_t hueco = ahoraMs - p.ultimaVezMs;
    if (hueco > MS_HUECO) p.vistoMs = 0;
    else if (hueco > 0) p.vistoMs += hueco;
    p.ultimaVezMs = ahoraMs;
    if (!p.confirmado && p.vistoMs >= MS_VALIDACION) {
        p.confirmado = true;
        p.vistoMs = MS_VALIDACION;
    }
}

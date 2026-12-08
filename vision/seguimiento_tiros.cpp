#include "vision/seguimiento_tiros.h"

#include "configuracion.h"

#include <algorithm>

namespace {

int limitar(int valor, int minimo, int maximo) {
    return std::max(minimo, std::min(valor, maximo));
}

} // namespace

int SeguimientoTiros::actualizar(int pinosEnPie, bool hayBola, bool hayBarra, int64_t ahoraMs,
                                 int pinosRack, int pinosAhora, int64_t msUltimoPino,
                                 int maxEnPie, bool pausaPinos, int pieCache) {
    if (pinosEnPie < 0) return -1;      // sin informacion de pinos
    if (maxEnPie < 0 || maxEnPie > 10) maxEnPie = 10;
    if (escenaDesdeMs_ == 0) escenaDesdeMs_ = ahoraMs;   // arranque: escena aun no lista

    // ------------------------------------------------------------------
    // Reanudacion tras la pausa de acomodo. La maquina ya recoloco los
    // pinos: se toma como base lo que el marcador espera en pie. Asi el
    // tiro siguiente puede puntuar aunque el validador tarde 0.5 s en
    // volver a confirmar el rack.
    // ------------------------------------------------------------------
    if (!pausaPinos && pausaPinos_) {
        pausaPinos_ = false;
        registroAlReanudar_ = false;
        escenaDesdeMs_ = ahoraMs;

        // Tiro armado por la bola que no se llego a registrar: la pausa del
        // primer tiro la inicio la barra antes de que la caida se
        // estabilizara y la barra no junto suficientes detecciones para
        // cerrarlo. Antes se borraba sin aviso; ahora se registra con la foto
        // tomada antes del barrido (misma regla que el cierre por barra).
        if (tiroEnCurso_ && bolaVista_ && !puntosRegistrados_ && pinosAntes_ > 0) {
            int piePre = (pieAntesBarra_ >= 0) ? pieAntesBarra_ : ultimoSinBarra_;
            if (piePre < 0) piePre = conteoAlArmarValido_ ? conteoAlArmar_ : 0;
            piePre = limitar(piePre, 0, pinosAntes_);
            const int base = std::min(vistosRack_, pinosAntes_);
            const bool cayo = (!conteoAlArmarValido_ || piePre < conteoAlArmar_) &&
                              caidaDentroDeVentana();
            const int caidos = cayo ? limitar(base - piePre, 0, 10) : 0;
            registrarCaidos(caidos, piePre, ahoraMs);
            cierreTexto_ += " [registrado al terminar la pausa]";
            // La barra ya se vio (fue la que inicio la pausa): confirma el
            // cambio de tiro en el mismo paso.
            confirmarCambio(ahoraMs);
            registroAlReanudar_ = true;
            return caidos;
        }

        if (puntosRegistrados_) {
            // La barra no se vio en toda la pausa. Los puntos ya estan
            // registrados; el marcador conserva el cambio de tiro pendiente
            // y lo confirmara al registrar el proximo tiro.
            puntosRegistrados_ = false;
            cambioConfirmado_ = false;
            aviso("Pausa sin barra: cambio de tiro pendiente", ahoraMs);
            cambioSinBarra_ = true;
        }
        pinosAntes_ = maxEnPie;
        ultimoSinBarra_ = maxEnPie;
        // La maquina recoloco los pinos: lo visto antes de la pausa ya no
        // sirve. La base medida se reconstruye con lo que la IA vea ahora.
        vistosRack_ = 0;
        ultimoEstable_ = -1;
        estableAntesDeCero_ = -1;
        pieAntesBarra_ = -1;
        ultimoCambioSinBarraMs_ = ahoraMs;
        ultimaCaidaMs_ = 0;
        tiroEnCurso_ = false;
        bolaVista_ = false;
        bolaCuadros_ = 0;
        ultimaBolaMs_ = 0;
        ultimaBolaValidaMs_ = 0;
        pendienteDesdeMs_ = 0;
        conteoAlArmarValido_ = false;
        if (!hayBarra) {
            enBarrido_ = false;
            cuadrosBarra_ = 0;
            cambioConfirmado_ = false;
        }
    }
    pausaPinos_ = pausaPinos;

    // ------------------------------------------------------------------
    // Conteo del rack y pinos que siguen en pie
    // ------------------------------------------------------------------
    int rack = (pinosRack >= 0) ? pinosRack : pinosEnPie;
    const int rackCrudo = limitar(rack, 0, 10);   // sin el tope del marcador
    rack = limitar(rack, 0, maxEnPie);
    int ahoraCuenta = (pinosAhora >= 0) ? pinosAhora : rack;
    ahoraCuenta = limitar(ahoraCuenta, 0, maxEnPie);

    if (!pausaPinos) {
        // Ultimo conteo medido SIN barra: es la referencia fiable de lo que
        // queda en pie justo antes de que la barredora tape los pinos.
        // Mientras la barra esta bajada no se actualiza: cuando parpadea, la
        // barra tapa los pinos, el detector deja de verlos y el conteo caeria
        // a 0 aunque sigan de pie. Si los pinos se ven, el conteo si es fiable
        // (una deteccion suelta de la barra no debe congelarlo).
        const bool barraReciente = (ultimaBarraMs_ > 0) &&
                                   (ahoraMs - ultimaBarraMs_ <= MS_CONGELAR_CONTEO);
        const bool pinosVisiblesAhora = (msUltimoPino >= 0) &&
                                        (msUltimoPino <= MS_CAIDA);
        if (!hayBarra && (!barraReciente || pinosVisiblesAhora)) {
            if (ultimoSinBarra_ != ahoraCuenta) {
                // Solo una caida que llega despues de un rack estable indica
                // un tiro. Al arrancar la maquina sube pinos (0 -> 10) y un
                // parpadeo de validacion no debe fabricar un tiro.
                if (ultimoSinBarra_ >= 0 && ahoraCuenta < ultimoSinBarra_ &&
                    (ahoraMs - ultimoCambioSinBarraMs_) >= MS_RACK_ESTABLE) {
                    ultimaCaidaMs_ = ahoraMs;
                }
                ultimoSinBarra_ = ahoraCuenta;
                ultimoCambioSinBarraMs_ = ahoraMs;
            }
        }
        // Ultimo conteo que se mantuvo quieto MS_FOTO_ESTABLE: es la foto que
        // vale si la barra entra sin bola en juego (la barra puede tapar los
        // pinos unos cuadros antes de que el detector la reconozca).
        if (!hayBarra && ultimoSinBarra_ >= 0 &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_FOTO_ESTABLE) {
            ultimoEstable_ = ultimoSinBarra_;
            if (ultimoEstable_ > 0) estableAntesDeCero_ = ultimoEstable_;
        }

        // La bola sigue en escena: la foto de "lo que queda antes de la
        // barra" se actualiza con ella. Cuando la bola se va la foto queda
        // fija: lo que la barredora tumbe despues no son puntos del jugador.
        if (pieAntesBarra_ >= 0 && hayBola && pinosVisiblesAhora) {
            pieAntesBarra_ = ahoraCuenta;
        }

        // Rack en pie: el maximo visto desde el ultimo tiro. Tras registrar
        // un tiro se ignora un momento el rack para no recontar los pinos que
        // acaban de caer (siguen en la ventana de MS_RACK).
        if (ahoraMs >= ignorarRackHastaMs_ && rack > pinosAntes_) pinosAntes_ = rack;

        // Base MEDIDA: maximo de pinos que la IA vio de verdad desde el ultimo
        // tiro (ventana MS_RACK, asi los parpadeos no la bajan). Los caidos se
        // calculan con esta base y con lo que se ve despues: un pino que la
        // IA no ve no cuenta ni antes ni despues, y no se convierte en un
        // pino derribado. pinosAntes_ (10, cache o rack) queda solo como tope.
        if (ahoraMs >= ignorarRackHastaMs_ && rack > vistosRack_) vistosRack_ = rack;

        // Rack nuevo: el marcador espera los 10 pinos y la maquina los
        // coloco. La IA a veces solo valida 7 (pinos quemados por la luz),
        // asi que la base debe ser 10 o el primer tiro contaria de menos.
        // Solo se hace con la escena estable y con la mayoria de los pinos
        // a la vista, para no inventar un rack completo a mitad de partida.
        const bool rackEstable =
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_RACK_ESTABLE;
        if (maxEnPie >= 10 && !tiroEnCurso_ && !puntosRegistrados_ && !hayBarra &&
            rackEstable && pinosVisiblesAhora && rack >= 5) {
            pinosAntes_ = 10;
        }

        // La bola se procesa tambien con la barra a la vista: hay
        // instalaciones donde la barra queda aparcada delante de los pinos.
        if (hayBola) {
            // Un solo cuadro con "bola" no arma el tiro: los reflejos y la
            // maquina dejan cajas sueltas de confianza muy baja. La bola real
            // se mantiene varios cuadros; dos dentro de la ventana bastan.
            if (bolaCuadros_ == 0 ||
                (ahoraMs - ultimaBolaMs_) > MS_BOLA_CONTINUIDAD) {
                bolaCuadros_ = 0;
            }
            ++bolaCuadros_;
            ultimaBolaMs_ = ahoraMs;
            if (bolaCuadros_ >= CUADROS_BOLA) ultimaBolaValidaMs_ = ahoraMs;

            if (bolaCuadros_ >= CUADROS_BOLA && pinosAntes_ > 0 &&
                !puntosRegistrados_) {
                if (!tiroEnCurso_) {
                    // Al armar el tiro se fija la base: en un rack nuevo son
                    // 10 pinos; en el segundo tiro, lo que el marcador espera
                    // como maximo y lo que se ve. Si el marcador esperaba mas
                    // pinos de los que hay (un conteo anterior se paso), se
                    // baja la base para no fabricar una caida inexistente.
                    if (pieCache >= 0) {
                        // Cache del primer tiro: la base es exactamente lo
                        // que dejo ese tiro (0 = strike, rack nuevo de 10).
                        // La deteccion del segundo tiro se compara contra
                        // esta base para registrar los verdaderos caidos.
                        pinosAntes_ = (pieCache == 0) ? 10 : pieCache;
                    } else if (maxEnPie >= 10 && rack >= 5) {
                        pinosAntes_ = 10;
                    } else if (pinosVisiblesAhora && rack > 0) {
                        pinosAntes_ = std::min(pinosAntes_, rack);
                    } else if (ultimoSinBarra_ >= 0) {
                        // Sin pinos a la vista, la ultima medida fiable es la
                        // referencia (p. ej. 0 si ya no queda ninguno).
                        pinosAntes_ = std::min(pinosAntes_, ultimoSinBarra_);
                    }
                    conteoAlArmarValido_ = pinosVisiblesAhora;
                    conteoAlArmar_ = ahoraCuenta;
                    inicioCaidaMs_ = 0;
                    // La caida se mide desde que aparece la bola: el hueco
                    // que ya existia entre la base y el conteo no es un tiro.
                    ultimoCambioSinBarraMs_ = ahoraMs;
                }
                bolaVista_ = true;
                tiroEnCurso_ = true;
                rackLevantado_ = false;   // si hay bola, decide el tiro normal
                cambioSinBarra_ = false;  // tiro nuevo: la barra ya es de este tiro
            }
        }
        // La bola caduca: una deteccion vieja no puede seguir armando el tiro.
        if (bolaVista_ && (ahoraMs - ultimaBolaMs_) > MS_BOLA_VIGENTE) {
            bolaVista_ = false;
            tiroEnCurso_ = false;
        }

        // ------------------------------------------------------------------
        // Puntos al caer los pinos. La bola armo el tiro y el conteo bajo de
        // forma sostenida: se registra en ese instante, sin esperar la barra.
        // ------------------------------------------------------------------
        // Condicion del jugador: la caida solo cuenta si en ese momento no
        // estaba bajando la barredora. Si se vio barra hace poco, el descenso
        // puede ser de la barredora: no se registra aqui, se decidira en el
        // cierre con la foto tomada antes de que la barra tocara los pinos.
        const int baseMedida = std::min(vistosRack_, pinosAntes_);

        // ------------------------------------------------------------------
        // Ventana bola -> caida. Los pinos que tumba la bola empiezan a caer
        // poco despues de verla; si el conteo empieza a bajar MAS TARDE, es
        // la maquina (deck/barra) llevandose los pinos tras un tiro nulo:
        // se registra el tiro como 0 en lugar de contarlos como caidos.
        // ------------------------------------------------------------------
        if (tiroEnCurso_ && !puntosRegistrados_) {
            const bool bajo = ahoraCuenta < baseMedida &&
                              (!conteoAlArmarValido_ || ahoraCuenta < conteoAlArmar_);
            if (!bajo) {
                inicioCaidaMs_ = 0;          // parpadeo recuperado
            } else if (inicioCaidaMs_ == 0) {
                inicioCaidaMs_ = ahoraMs;    // empieza la caida
            }
            if (inicioCaidaMs_ > 0 && bolaVista_ && !caidaDentroDeVentana()) {
                const int enPie = conteoAlArmarValido_ ? conteoAlArmar_ : baseMedida;
                const int r = registrarCaidos(0, enPie, ahoraMs);
                cierreTexto_ += " [caida tardia: la maquina, tiro nulo]";
                return r;
            }
        }

        if (!puntosRegistrados_ && !hayBarra && !barraReciente && tiroEnCurso_ &&
            pinosAntes_ > 0 &&
            ahoraCuenta < baseMedida &&
            (!conteoAlArmarValido_ || ahoraCuenta < conteoAlArmar_) &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_CAIDA) {
            const int caidos = baseMedida - ahoraCuenta;
            return registrarCaidos(caidos, ahoraCuenta, ahoraMs);
        }

        // Caida SIN bola: la IA no vio la bola (rapida o tapada) pero el
        // conteo bajo de golpe despues de un rack estable y se quedo quieto.
        // Se registra sin esperar la barra, con la misma regla de vistos
        // antes - vistos despues. Se exigen MIN_CAIDA_SIN_BOLA pinos: un solo
        // pino que deja de verse puede ser un parpadeo de la IA; ese caso
        // sigue esperando la barra.
        const bool caidaSinBolaReciente =
            (ultimaCaidaMs_ > 0) && (ahoraMs - ultimaCaidaMs_ <= MS_TIRO_POR_CAIDA);
        // Si el rack COMPLETO (10) desaparece de golpe sin que se haya
        // visto la bola, casi siempre es la maquina levantando los pinos
        // tras una canaleta: no se registran 10 (strike falso). Se deja el
        // frame abierto y la barra lo cerrara como 0. Una caida parcial
        // (10 -> 4) o un rack parcial que llega a 0 si se registra.
        const bool rackCompletoSeFue = (baseMedida >= 10 && ahoraCuenta == 0);

        // 2.o tiro, canaleta sin bola: la barra paso y ahora la maquina puso
        // un rack nuevo. Ese es el cierre real del frame: se apunta 0.
        if (canaletaPendiente_ &&
            (puntosRegistrados_ || tiroEnCurso_ ||
             (ahoraMs - canaletaPendienteMs_) > MS_CANALETA_PENDIENTE)) {
            canaletaPendiente_ = false;
            rackNuevoDesdeMs_ = 0;
        }
        if (canaletaPendiente_) {
            const bool rackNuevo = !hayBarra &&
                                   rackCrudo >= std::max(MIN_RACK_NUEVO, maxEnPie + 3);
            if (!rackNuevo) {
                rackNuevoDesdeMs_ = 0;
            } else if (rackNuevoDesdeMs_ == 0) {
                rackNuevoDesdeMs_ = ahoraMs;
            } else if ((ahoraMs - rackNuevoDesdeMs_) >= MS_RACK_NUEVO) {
                canaletaPendiente_ = false;
                rackNuevoDesdeMs_ = 0;
                registrarCaidos(0, 10, ahoraMs);
                confirmarCambio(ahoraMs);
                registroSinBola_ = true;
                // La maquina ya hizo su ciclo: la app no abre otra pausa.
                registroAlReanudar_ = true;
                cierreTexto_ = "Puntos: 2.o tiro caidos=0 [barra sin bola y rack nuevo: "
                               "canaleta]";
                cierreNuevo_ = true;
                return 0;
            }
        }
        // La barra manda: en cuanto el 0 se mantiene quieto se congela el
        // tiro en 0. Lo que pase despues (pinos arriba, rack que vuelve) es
        // de la maquina. Lo cierra la barra; si no se detecta, el respaldo.
        if (!rackLevantado_ && rackCompletoSeFue && !puntosRegistrados_ && !tiroEnCurso_ &&
            caidaSinBolaReciente && ultimoSinBarra_ == 0 &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_FOTO_ESTABLE) {
            rackLevantado_ = true;
            rackLevantadoMs_ = ahoraMs;
            // Si antes de llegar a 0 el conteo se quedo quieto en 1-9 (p. ej.
            // tiro de 8 sin bola vista y la maquina levanta los 2 que quedan
            // antes de 1.5 s), esos son los pinos del jugador: se congela ese
            // tiro. Si paso de 10 directo a 0, es la maquina: 0.
            const int piso = estableAntesDeCero_;
            caidosCongelados_ = (piso > 0 && piso < baseMedida) ? (baseMedida - piso) : 0;
            aviso("Los 10 se fueron sin bola: la maquina. Tiro congelado en " +
                      std::to_string(caidosCongelados_) + ", lo cierra la barra",
                  ahoraMs);
        }
        if (rackLevantado_ && !puntosRegistrados_ && !tiroEnCurso_ && !hayBarra &&
            (ahoraMs - rackLevantadoMs_) >= MS_RACK_LEVANTADO_SIN_BARRA) {
            const int k = caidosCongelados_;
            registrarCaidos(k, k > 0 ? 10 - k : 10, ahoraMs);
            registroSinBola_ = (k == 0);
            cierreTexto_ = "Puntos: rack=10 caidos=" + std::to_string(k) +
                           " [los 10 se fueron sin bola y la barra no se vio]";
            return k;
        }
        if (!puntosRegistrados_ && !tiroEnCurso_ && !hayBarra && !barraReciente &&
            caidaSinBolaReciente && pinosAntes_ > 0 && !rackCompletoSeFue &&
            (baseMedida - ahoraCuenta) >= MIN_CAIDA_SIN_BOLA &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_SIN_BOLA) {
            const int caidos = baseMedida - ahoraCuenta;
            const int r = registrarCaidos(caidos, ahoraCuenta, ahoraMs);
            cierreTexto_ += " [sin bola detectada]";
            return r;
        }
    }

    // ------------------------------------------------------------------
    // Barra barredora: solo confirma que el tiro termino. Se procesa
    // tambien durante la pausa de acomodo, para no perder el cambio de
    // turno si la barra baja mientras la maquina recoloca.
    // ------------------------------------------------------------------
    if (hayBarra && !barraPresente_) {
        barraApareceMs_ = ahoraMs;
        // Escena lista para tirar al llegar la barra: rack quieto, sin un
        // registro, pausa o tiro manual reciente. Solo asi un ciclo de barra
        // sin caida se puede tomar como canaleta.
        barraEnEscenaLista_ =
            !puntosRegistrados_ && (ahoraMs - escenaDesdeMs_) >= MS_ESCENA_LISTA &&
            (ahoraMs - ultimoCambioSinBarraMs_) >= MS_RACK_ESTABLE;
        // Foto de lo que queda ANTES de que la barredora toque los pinos:
        // es la referencia para no sumar como puntos lo que tumbe la barra.
        const bool visiblesBarra = (msUltimoPino >= 0) && (msUltimoPino <= MS_CAIDA);
        if (!tiroEnCurso_ && ultimoEstable_ >= 0) {
            // Sin bola en juego: lo que se ve al detectar la barra puede estar
            // ya tapado por ella (o incluir pinos de la maquina). Vale el
            // ultimo conteo que estuvo quieto antes de que llegara.
            pieAntesBarra_ = ultimoEstable_;
        } else {
            pieAntesBarra_ = visiblesBarra ? ahoraCuenta : ultimoSinBarra_;
        }
    }
    barraPresente_ = hayBarra;

    if (hayBarra) {
        ultimaBarraMs_ = ahoraMs;

        // Si la barra se queda a la vista mucho tiempo, se rearma el cierre
        // para no bloquear los tiros siguientes.
        if (enBarrido_ && registroMs_ > 0 &&
            (ahoraMs - registroMs_) >= MS_MAX_BARRIDO) {
            enBarrido_ = false;
            cambioConfirmado_ = false;
            cuadrosBarra_ = 0;
        }

        if (!enBarrido_ && !cambioConfirmado_) {
            if (cuadrosBarra_ == 0 || (ahoraMs - primeraBarraMs_) > MS_VENTANA_BARRA) {
                primeraBarraMs_ = ahoraMs;
                cuadrosBarra_ = 0;
            }
            ++cuadrosBarra_;

            // En la pista real la barra a veces solo se detecta en cuadros
            // sueltos. Si los puntos ya estan registrados, o la bola armo el
            // tiro y los pinos no se ven, un solo cuadro es suficiente.
            const bool sinPinosVisibles = (msUltimoPino >= 0) &&
                                          (msUltimoPino > MS_CAIDA);
            const bool cuentaQuieta =
                (ahoraMs - ultimoCambioSinBarraMs_) >= MS_ESTABLE_CAIDA;
            // Bola ya fuera de escena: la canaleta del 2.o tiro (pinos a la
            // vista, sin pausa) tambien cierra con una sola deteccion.
            const bool bolaSeFue =
                tiroEnCurso_ && bolaVista_ && (ahoraMs - ultimaBolaMs_) >= MS_POST_BOLA;
            const bool cierreRapido =
                (tiroEnCurso_ || puntosRegistrados_) &&
                (sinPinosVisibles || pausaPinos_ || bolaSeFue) && cuentaQuieta;
            // Rack levantado sin bola: un cuadro de barra basta para cerrar.
            const int necesarios = (cierreRapido || rackLevantado_) ? 1 : CUADROS_BARRA;

            if (cuadrosBarra_ >= necesarios) {
                cuadrosBarra_ = 0;

                if (ahoraMs >= enfriamientoMs_) {
                    // Foto de lo que queda. Con la barra aparcada los pinos
                    // siguen a la vista y el conteo reciente es fiable. Si la
                    // barra los tapa, se usa el ultimo conteo medido sin
                    // barra, antes de que el barrido los ocultara.
                    const bool pinosVisiblesAhora =
                        (msUltimoPino >= 0) && (msUltimoPino <= MS_CAIDA);
                    int despues = (pinosVisiblesAhora || ultimoSinBarra_ < 0)
                                      ? ahoraCuenta
                                      : ultimoSinBarra_;
                    despues = limitar(despues, 0, pinosAntes_);
                    despues = std::min(despues, maxEnPie);

                    // La barra manda: los 10 se fueron sin bola, el tiro
                    // vale 0 aunque la barra llegue con los pinos arriba.
                    if (!puntosRegistrados_ && rackLevantado_ && !tiroEnCurso_) {
                        const int k = caidosCongelados_;
                        registrarCaidos(k, k > 0 ? 10 - k : 10, ahoraMs);
                        confirmarCambio(ahoraMs);
                        registroSinBola_ = (k == 0);
                        cierreTexto_ = "Puntos: rack=10 caidos=" + std::to_string(k) +
                                       " [los 10 se fueron sin bola, la barra cierra]";
                        cierreNuevo_ = true;
                        return k;
                    }

                    if (!puntosRegistrados_) {
                        const bool caidaReciente =
                            (ultimaCaidaMs_ > 0) &&
                            (ahoraMs - ultimaCaidaMs_ <= MS_TIRO_POR_CAIDA);
                        // Solo hay caida si el conteo bajo desde que se armo
                        // el tiro (o si la caida acaba de ocurrir sin bola).
                        // El hueco que ya existia entre la base y la IA no es
                        // un tiro: evita fabricar puntos al reanudar la pausa.
                        const bool cayoDesdeElArme =
                            !conteoAlArmarValido_ || (despues < conteoAlArmar_) ||
                            caidaReciente;
                        // Los puntos del jugador son los que cayeron ANTES de
                        // que la barredora tocara los pinos: la foto tomada al
                        // bajar la barra (pieAntesBarra_) excluye lo que la
                        // propia barra tumba despues.
                        const int piePreBarrido =
                            (pieAntesBarra_ >= 0)
                                ? limitar(pieAntesBarra_, 0, pinosAntes_)
                                : despues;
                        // Misma regla que la caida: base medida (lo que la
                        // IA vio en pie) menos lo que se ve antes del barrido.
                        const int baseCierre = std::min(vistosRack_, pinosAntes_);
                        // Con la bola en juego solo cuenta una caida que
                        // empezo dentro de la ventana de la bola.
                        const bool caidaDeLaBola = !tiroEnCurso_ || caidaDentroDeVentana();
                        const int caidos =
                            (cayoDesdeElArme && caidaDeLaBola)
                                ? limitar(baseCierre - piePreBarrido, 0, 10)
                                : 0;
                        const bool rackRecuperado =
                            (pinosRack >= 0) && (pinosRack >= pinosAntes_);
                        permiteSoloBola_ =
                            (ahoraMs - barraApareceMs_ <= MS_VENTANA_BARRA) ||
                            (bolaVista_ &&
                             (ahoraMs - ultimaBolaMs_ >= MS_POST_BOLA));

                        // Se registra si hubo un tiro real:
                        //   - cayeron pinos y se vio la bola
                        //   - cayeron pinos aunque YOLO no viera la bola: el
                        //     conteo bajo despues de un rack estable. Se exige
                        //     que el rack NO se haya recuperado antes del
                        //     barrido: si los pinos "caidos" reaparecen, era
                        //     la maquina recolocando.
                        //   - no cayo ninguno pero la bola salio de escena
                        //     (canaleta)
                        const bool sinBolaCercana =
                            (ultimaBolaValidaMs_ == 0) ||
                            ((ahoraMs - ultimaBolaValidaMs_) <= MS_TIRO_POR_CAIDA);
                        const bool registra =
                            (pinosAntes_ > 0) &&
                            ((caidos > 0 &&
                              (tiroEnCurso_ ||
                               (caidaReciente && !rackRecuperado &&
                                sinBolaCercana))) ||
                             (caidos == 0 && tiroEnCurso_ && bolaVista_ &&
                              permiteSoloBola_));

                        // 2.o tiro en 0 con bola: tambien espera el rack
                        // nuevo. Una bola fantasma (reflejo, la bola del
                        // 1.er tiro en el foso) mas la barra cerraba el frame.
                        if (registra && caidos == 0 && maxEnPie < 10) {
                            tiroEnCurso_ = false;
                            bolaVista_ = false;
                            bolaCuadros_ = 0;
                            if (!canaletaPendiente_) {
                                canaletaPendiente_ = true;
                                canaletaPendienteMs_ = ahoraMs;
                                rackNuevoDesdeMs_ = 0;
                                aviso("2.o tiro en 0: se apunta cuando la maquina ponga el "
                                      "rack nuevo",
                                      ahoraMs);
                            }
                            enfriamientoMs_ = ahoraMs + MS_ENFRIAMIENTO;
                            return -1;
                        }
                        if (registra) {
                            registrarCaidos(caidos, despues, ahoraMs);
                            // El mismo barrido que permitio medir la
                            // canaleta confirma el cambio de tiro.
                            confirmarCambio(ahoraMs);
                            return caidos;
                        }

                        // Barra tardia del tiro anterior: la pausa termino sin
                        // verla y ahora aparece sin bola ni caida. Solo
                        // confirma el cambio pendiente; NO es un 0 nuevo
                        // (eso cerraba el frame: 8 + 0 fantasma).
                        if (cambioSinBarra_ && !tiroEnCurso_ && caidos == 0) {
                            cambioSinBarra_ = false;
                            confirmarCambio(ahoraMs);
                            cierreTexto_ = "Barra tardia del tiro anterior: solo confirma el "
                                           "cambio (no se registra 0)";
                            cierreNuevo_ = true;
                            return -1;
                        }

                        // Canaleta sin bola vista: la barra hizo su ciclo con
                        // la escena lista y no cayo ningun pino. La maquina
                        // solo baja la barra si paso una bola: es un 0.
                        if (!tiroEnCurso_ && caidos == 0 && barraEnEscenaLista_ &&
                            pinosAntes_ > 0 && vistosRack_ > 0 && maxEnPie < 10) {
                            // 2.o tiro: la barra sola no basta (parpadeos de
                            // la barra = frame fantasma). Se espera el rack
                            // nuevo que pone la maquina al cerrar el frame.
                            if (!canaletaPendiente_) {
                                canaletaPendiente_ = true;
                                canaletaPendienteMs_ = ahoraMs;
                                rackNuevoDesdeMs_ = 0;
                                aviso("Barra sin bola en el 2.o tiro: se apunta 0 solo si la "
                                      "maquina pone el rack nuevo",
                                      ahoraMs);
                            }
                        } else if (!tiroEnCurso_ && caidos == 0 && barraEnEscenaLista_ &&
                            pinosAntes_ > 0 && vistosRack_ > 0) {
                            registrarCaidos(0, despues, ahoraMs);
                            confirmarCambio(ahoraMs);
                            registroSinBola_ = true;
                            cierreTexto_ = "Puntos: rack=" + std::to_string(antesBarrido_) +
                                           " caidos=0 [ciclo de barra sin bola: canaleta]";
                            cierreNuevo_ = true;
                            return 0;
                        }
                    }

                    if (puntosRegistrados_) {
                        confirmarCambio(ahoraMs);
                    } else {
                        // Barra a la vista sin tiro (p. ej. esperando al
                        // jugador): no cierra nada. Tras un respiro puede
                        // volver a confirmar.
                        enfriamientoMs_ = ahoraMs + MS_ENFRIAMIENTO;
                        // Lo que tumbe o tape esta barra no es una caida del
                        // jugador: se olvida la ultima medida para que, al
                        // irse la barra, el hueco no parezca un tiro sin bola.
                        ultimaCaidaMs_ = 0;
                        ultimoSinBarra_ = -1;
                        aviso("Barrido sin tiro: rack=" +
                                  std::to_string(pinosAntes_) +
                                  " enPie=" + std::to_string(despues) +
                                  " bola=" + (bolaVista_ ? "si" : "no"),
                              ahoraMs);
                    }
                }
            }
        }
    } else {
        // La barra se fue: el barrido termino y se puede confirmar el
        // proximo tiro.
        if (enBarrido_ && (ahoraMs - ultimaBarraMs_ > MS_FIN_BARRIDO)) {
            enBarrido_ = false;
            cuadrosBarra_ = 0;
            cambioConfirmado_ = false;
        }
        if (cuadrosBarra_ > 0 &&
            (ahoraMs - primeraBarraMs_) > MS_VENTANA_BARRA) {
            cuadrosBarra_ = 0;
        }
    }

    return -1;
}

bool SeguimientoTiros::caidaDentroDeVentana() const {
    if (inicioCaidaMs_ <= 0) return false;
    // Referencia: ultima bola confirmada (2+ cuadros). Si no la hay, la
    // ultima deteccion suelta.
    const int64_t bola = (ultimaBolaValidaMs_ > 0) ? ultimaBolaValidaMs_ : ultimaBolaMs_;
    if (bola <= 0) return false;
    return (inicioCaidaMs_ - bola) <= MS_VENTANA_BOLA_CAIDA;
}

void SeguimientoTiros::tiroManual(int64_t ahoraMs, int enPieEsperado) {
    // El operador registro el tiro con el teclado: el tiro que la vision
    // tuviera armado (o una caida aun sin estabilizar) ya esta en el
    // marcador. Se olvida para no registrarlo otra vez.
    if (enPieEsperado < 0 || enPieEsperado > 10) enPieEsperado = 10;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    conteoAlArmarValido_ = false;
    puntosRegistrados_ = false;
    cambioConfirmado_ = false;
    cambioTurno_ = false;
    pendienteDesdeMs_ = 0;
    pinosAntes_ = enPieEsperado;
    vistosRack_ = 0;
    ultimoEstable_ = -1;
    ultimoSinBarra_ = -1;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    registroAlReanudar_ = false;
    registroSinBola_ = false;
    rackLevantado_ = false;
    cambioSinBarra_ = false;
    canaletaPendiente_ = false;
    rackNuevoDesdeMs_ = 0;
    estableAntesDeCero_ = -1;
    inicioCaidaMs_ = 0;
    escenaDesdeMs_ = ahoraMs;
    cierreTexto_ = "Tiro manual: seguimiento reiniciado (no se registra otra vez)";
    cierreNuevo_ = true;
}

int SeguimientoTiros::registrarCaidos(int caidos, int enPieDespues, int64_t ahoraMs) {
    caidos = limitar(caidos, 0, 10);
    enPieDespues = limitar(enPieDespues, 0, 10);

    registroAlReanudar_ = false;
    registroSinBola_ = false;
    rackLevantado_ = false;
    cambioSinBarra_ = false;
    estableAntesDeCero_ = -1;
    inicioCaidaMs_ = 0;
    escenaDesdeMs_ = ahoraMs;
    antesBarrido_ = pinosAntes_;
    despuesBarrido_ = enPieDespues;
    puntosRegistrados_ = true;
    cambioConfirmado_ = false;
    registroMs_ = ahoraMs;
    pendienteDesdeMs_ = ahoraMs;
    countAlRegistrar_ = enPieDespues;
    pinosAntes_ = enPieDespues;
    ultimoSinBarra_ = enPieDespues;
    vistosRack_ = enPieDespues;
    ultimoEstable_ = enPieDespues;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaCaidaMs_ = 0;
    conteoAlArmarValido_ = false;

    cierreTexto_ = "Puntos: rack=" + std::to_string(antesBarrido_) +
                   " enPie=" + std::to_string(enPieDespues) +
                   " caidos=" + std::to_string(caidos) +
                   " (registrados al caer los pinos)";
    cierreNuevo_ = true;
    return caidos;
}

void SeguimientoTiros::confirmarCambio(int64_t ahoraMs) {
    cambioSinBarra_ = false;
    estableAntesDeCero_ = -1;
    cambioTurno_ = true;
    cambioConfirmado_ = true;
    enBarrido_ = true;
    puntosRegistrados_ = false;
    pendienteDesdeMs_ = 0;
    tiroEnCurso_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    registroMs_ = ahoraMs;
    escenaDesdeMs_ = ahoraMs;
    pinosAntes_ = countAlRegistrar_;
    ultimoSinBarra_ = countAlRegistrar_;
    vistosRack_ = countAlRegistrar_;
    ultimoEstable_ = countAlRegistrar_;
    pieAntesBarra_ = -1;
    ultimoCambioSinBarraMs_ = ahoraMs;
    ignorarRackHastaMs_ = ahoraMs + MS_RACK;
    conteoAlArmarValido_ = false;

    cierreTexto_ = "Barra: cambio de tiro confirmado (en pie=" +
                   std::to_string(countAlRegistrar_) + ")";
    cierreNuevo_ = true;
}

bool SeguimientoTiros::tomarCambioTurno() {
    if (!cambioTurno_) return false;
    cambioTurno_ = false;
    return true;
}

bool SeguimientoTiros::tomarUltimoCierre(std::string& texto) {
    if (!cierreNuevo_) return false;
    texto = cierreTexto_;
    cierreNuevo_ = false;
    return true;
}

void SeguimientoTiros::reiniciar() {
    tiroEnCurso_ = false;
    enBarrido_ = false;
    bolaVista_ = false;
    bolaCuadros_ = 0;
    pinosAntes_ = 0;
    vistosRack_ = 0;
    ultimoEstable_ = -1;
    ultimoSinBarra_ = -1;
    pieAntesBarra_ = -1;
    cuadrosBarra_ = 0;
    ultimoCambioSinBarraMs_ = 0;
    ultimoAvisoMs_ = 0;
    primeraBarraMs_ = 0;
    ultimaBarraMs_ = 0;
    ultimaBolaMs_ = 0;
    ultimaBolaValidaMs_ = 0;
    ultimaCaidaMs_ = 0;
    barraPresente_ = false;
    barraApareceMs_ = 0;
    pendienteDesdeMs_ = 0;
    puntosRegistrados_ = false;
    cambioConfirmado_ = false;
    cambioTurno_ = false;
    antesBarrido_ = 0;
    despuesBarrido_ = 0;
    permiteSoloBola_ = false;
    enfriamientoMs_ = 0;
    registroMs_ = 0;
    countAlRegistrar_ = 0;
    ignorarRackHastaMs_ = 0;
    pausaPinos_ = false;
    conteoAlArmarValido_ = false;
    conteoAlArmar_ = 0;
    registroAlReanudar_ = false;
    inicioCaidaMs_ = 0;
    escenaDesdeMs_ = 0;
    barraEnEscenaLista_ = false;
    registroSinBola_ = false;
    rackLevantado_ = false;
    rackLevantadoMs_ = 0;
    caidosCongelados_ = 0;
    estableAntesDeCero_ = -1;
    cambioSinBarra_ = false;
    canaletaPendiente_ = false;
    canaletaPendienteMs_ = 0;
    rackNuevoDesdeMs_ = 0;
    cierreNuevo_ = false;
    cierreTexto_.clear();
}

void SeguimientoTiros::aviso(const std::string& texto, int64_t ahoraMs) {
    if (ahoraMs - ultimoAvisoMs_ < 3000) return;
    ultimoAvisoMs_ = ahoraMs;
    cierreTexto_ = texto;
    cierreNuevo_ = true;
}

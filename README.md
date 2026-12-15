# BolicheIA — Estado actual del proyecto

> **Última actualización:** 05/12/2026 (rama `version-de-pruebas-3`)
> **Repositorio:** <https://github.com/SanchezCesarSis/BolicheIA> (rama `main`)
> **Binario verificado:** `cmake-build-debug/Boliche_inteligente.exe` (29/11/2026 19:29)
> **Estado:** funcional en pruebas con video; validación en pista real pendiente.

> **Si eres un agente o vas a modificar el código: lee este README completo antes de tocar nada.**
> Las secciones **4 (decisiones)**, **5 (tiempos)** y **8 (validación)** explican por qué
> están las cosas como están y qué se rompe si se cambian sin medir. El proyecto no tiene
> tests dentro del repositorio; la validación se hace con un harness externo y con videos
> reales. No cambies varios tiempos o umbrales a la vez.

---

## 1. Qué hace la aplicación

Aplicación de escritorio para Windows que automatiza el marcador de una pista de bolos
usando una cámara que mira la pista desde el foso:

- Detecta **pinos en pie**, **bola** y **barra barredora** con un modelo YOLOv11 en ONNX.
- Registra los puntos **cuando caen los pinos**, sin esperar a la barra.
- Usa la **barra barredora** solo para confirmar que el tiro terminó y avanzar el turno.
- Hace una **pausa de 14 s** después de cada tiro (también en canaleta) para no contar
  los pinos que la máquina recoloca.
- Muestra el **tablero fullscreen** en el monitor secundario y la **cámara con HUD** en el
  monitor principal (con un solo monitor, el tablero va fullscreen en el principal).
- Permite **4 a 8 jugadores**, con nombres configurables al inicio.
- Tiene fallback manual por teclado por si la visión falla.

El nombre `procesarVideo()` es histórico: la aplicación abre una **cámara en vivo**, no un
archivo de video. Los videos se usan solo en el harness de validación externo.

---

## 2. Cómo se usa

### Inicio

1. Se abre el tablero fullscreen (prioridad visual).
2. Se abre la ventana **Configuración - Boliche IA**:
   - cantidad de jugadores (4–8),
   - nombre de cada jugador (solo letras A-Z, máximo 10; con confirmación).
   - `ESC` cancela y arranca con 4 jugadores por defecto.
3. Se carga el modelo ONNX y se conecta la cámara.
4. Si la cámara no está disponible, la app **no se cierra**: muestra un aviso y reintenta
   cada 2 s.

### Controles

| Tecla | Acción |
|---|---|
| `ESC` `ESC` | Salir (doble pulsación en 3 s; la primera solo avisa) |
| `R` | **Reiniciar la partida.** Tras la clave pregunta en la banda morada "NUEVOS JUGADORES?": `S` vuelve a abrir la configuración de partida (cantidad y nombres) y empieza con esos jugadores; `N` reinicia con los mismos jugadores; `Esc` (o 20 s sin respuesta) cancela y la partida sigue. Sin clave configurada, `R` pide doble pulsación antes de la pregunta |
| `Enter` / `Espacio` | Confirmar manualmente un cambio de tiro pendiente |
| `T` | Registrar un strike manual (10 pinos) |
| `0`–`9` | Registrar manualmente los pinos caídos en el tiro actual |
| `Z` | **Repetir tiro:** borra el último tiro registrado (p. ej. un 0 fantasma) y el turno vuelve a ese jugador y tiro. Se puede pulsar varias veces para borrar más tiros hacia atrás |
| `C` + `0`–`9`/`T` | Corregir el **último tiro registrado** (ver §4.12). `ESC` cancela la corrección sin cerrar la app; se cancela sola a los 10 s |
| `L` | **Luz de la pista:** cambia entre luz AZUL (cámara a color, pinos de `pinos.onnx` + franjas rojas del cuello) y luz BLANCA (cámara en B/N, igual que la versión estable). Se recuerda en `luz_pista.txt` junto al .exe; `BOLICHEIA_LUZ=azul|blanca` manda. El tablero lo muestra abajo a la derecha (punto y "LUZ AZUL" o "LUZ BLANCA") |
| `Ctrl`+`K` (o `Shift`+`K`) | **Cambiar la contraseña** sin tocar código: pide la clave actual, luego la nueva dos veces (mínimo 4 caracteres, `Esc` cancela). Se guarda en `clave_atajos.txt` junto al .exe y vale desde ese momento |
| `N` | **Nombre de la pista:** se escribe el nombre nuevo (A-Z, 0-9 y espacio, máx. 12) y `Enter` lo guarda (`Esc` cancela). Sale en el encabezado del tablero y se guarda en `nombre_pista.txt` (Pista 2: `pista2_nombre_pista.txt`) |
| `V` | **Elegir la cámara:** muestra en el tablero la lista de cámaras con su número ("en uso" = la de esta pista; entre paréntesis la de la otra pista). Se pulsa el número y la cámara se abre en el momento; se recuerda por nombre para esta pista. `Esc` cancela |
| `Tab` | **Dos pistas:** pasa el teclado a la otra pista. **No pide contraseña** |
| `P` | **Pausa:** congela la visión (no cuenta ni registra tiros) y muestra "JUEGO EN PAUSA". `P` otra vez reanuda; al reanudar la visión empieza de cero con lo que espera el marcador |

**Contraseña de los atajos.** Todas las teclas de la tabla (también `L`, `P`, `N` y `V`; menos `Tab`) piden contraseña para que ningún jugador las use: la primera pulsación abre `CLAVE: ____` en la banda morada; se teclea la clave y `Enter` (`Esc` cancela, `Retroceso` borra). Si es correcta se ejecuta solo esa tecla; **cada atajo vuelve a pedir la clave**. Con clave, `R` y `ESC` ya no piden doble pulsación (la clave es la confirmación). Única excepción: el valor que se teclea después de `C` pasa sin clave. Con 3 claves incorrectas el teclado se bloquea 30 s. La clave sale de `clave_atajos.txt` (la que se pone con `Ctrl`+`K`); si no existe, de `BOLICHEIA_CLAVE` en el `.bat`, y si no, de `CLAVE_ATAJOS` en `configuracion.h` (**2026** por defecto). Para volver a la de fábrica basta borrar `clave_atajos.txt`.

### Dos pistas en una PC y un solo monitor

Desde el 10/12/2026 (`version-cesar`) una PC atiende **2 pistas** (`NUMERO_PISTAS=2` en `configuracion.h`; `set BOLICHEIA_PISTAS=1` en el `.bat` vuelve a una sola pista con el tablero maximizado).

- Se abre el programa una vez: esa es la **Pista 1**, y ella abre la **Pista 2** (el mismo .exe con `BOLICHEIA_PISTA=2`, con su consola minimizada). Cada pista es un proceso con su cámara, su IA y su partida. Si se vuelve a abrir el .exe, no se duplica: trae al frente la pista ya abierta.
- **Pantalla:** el tablero de la Pista 1 ocupa la mitad izquierda y el de la Pista 2 la derecha, **sin barra de título ni bordes y encima de la barra de tareas** (como un fullscreen partido en dos; `DOS_PISTAS_SIN_BORDES=false` vuelve a ventanas normales sobre el área útil). Para salir: `ESC` con la clave en cada pista. El encabezado muestra el nombre de la pista. Las ventanas de cámara quedan al fondo, cada una en su mitad.
- **Teclado:** las teclas van a la pista activa. La pista activa tiene **marco verde** y la etiqueta **TECLADO** bajo su nombre. `Tab` pasa a la otra pista. Al pedir la clave la banda dice en qué pista se está tecleando ("PISTA 2:  CLAVE: ...").
- **Configuración por pista:** al arrancar cada pista muestra su propia ventana de configuración, centrada en su mitad, y se pueden llenar en cualquier orden (`Tab` pasa de una a otra; al inicio el teclado lo tiene la Pista 1). Cada configuración solo recupera el foco dentro de su propia pista.
- **Archivos por pista:** la Pista 1 usa los nombres de siempre; la Pista 2 les antepone `pista2_` (`pista2_luz_pista.txt`, `pista2_nombre_pista.txt`, `pista2_depuracion\`, `%LOCALAPPDATA%\BolicheIA\pista2_camara_preferida.txt`). La **contraseña es una sola** (`clave_atajos.txt`): si se cambia con `Ctrl`+`K` en una pista, vale en las dos.
- **Cámaras:** sin preferencia guardada, la Pista 1 toma la cámara USB/externa mejor puntuada y la Pista 2 la siguiente que no sea la de la Pista 1. `V` elige a mano (y desde ese momento esa pista usa solo esa cámara, sin tomar la de la otra si se desconecta). `BOLICHEIA_CAMARA` fuerza la de la Pista 1 y `BOLICHEIA_CAMARA2` la de la Pista 2.
- La GPU carga los modelos dos veces (uno por pista).

### Desplegar en otra PC (empaquetar.bat)

1. Compila en **Release** (CLion: perfil Release).
2. Doble clic a `empaquetar.bat` en la raíz del repo. Busca el build en `cmake-build-release`
   (o pásale la carpeta: `empaquetar.bat cmake-build-release`). `/sincuda` omite las DLL de CUDA.
3. Resultado: `dist\BolicheIA\` y `dist\BolicheIA.zip` (no se sube a git). Trae el .exe, las DLL
   de OpenCV / ONNX Runtime / Visual C++, `bolos.onnx`, `logo.png`, las DLL de CUDA en `cuda\`
   (~1.6 GB), `Iniciar BolicheIA.bat` y `LEEME.txt`.
4. En la otra PC: descomprimir y abrir `Iniciar BolicheIA.bat`. Necesita Windows 10/11 x64 y
   driver NVIDIA actualizado (sin GPU usa la CPU). El programa trabaja desde la carpeta del .exe:
   busca ahí `bolos.onnx`, `logo.png` y `cuda\`.

### Ventanas

- **Tablero:** fullscreen en el monitor secundario (o en el principal si no hay otro).
  Muestra los 10 frames de cada jugador, el total y un pie con el turno actual, los pinos en
  pie y los puntos del último tiro.
- **Cámara:** ventana principal con HUD: latencia/FPS de la IA, nombre de la cámara,
  jugador/frame/tiro, pinos en pie / validando / esperados, último tiro y el estado del
  seguimiento (pausa, cambio pendiente, puntos registrados, tiro en curso). También dibuja
  las cajas de pinos (con % de validación), bola y barra. El realce de luz azul es solo
  visual; la imagen que va al detector se procesa aparte.

### Cámara

- Se pide a **1280×720** por DirectShow (`CAP_DSHOW`), que tolera desconexiones mejor que
  MSMF.
- Se prefiere una cámara **física externa**; las virtuales (OBS, Snap, ManyCam, etc.) se
  prueban al final.
- La cámara elegida se recuerda **por nombre** en:
  `%LOCALAPPDATA%\BolicheIA\camara_preferida.txt`
- Se puede forzar un índice con `BOLICHEIA_CAMARA=0`, `1`, etc.

### Variables de entorno

| Variable | Efecto |
|---|---|
| `BOLICHEIA_CAMARA` | Fuerza el índice de cámara |
| `BOLICHEIA_BRILLO` | Brillo de cámara |
| `BOLICHEIA_CONTRASTE` | Contraste |
| `BOLICHEIA_SATURACION` | Saturación |
| `BOLICHEIA_GAMMA` | Gamma del driver |
| `BOLICHEIA_GANANCIA` | Ganancia |
| `BOLICHEIA_EXPOSICION` | Exposición (DirectShow: log2 s; `-4` ≈ 1/16 s) |
| `BOLICHEIA_AUTO_EXPOSICION` | `0` = manual, `1` = automática |
| `BOLICHEIA_DEBUG=1` | Guarda cuadros del tiro/barrido en `depuracion/` |
| `BOLICHEIA_PINO_BASE_MIN` | Base mínima de un pino (fracción del alto, por defecto 0.39). Con la cámara del foso actual se recomienda `0.45` para ignorar los pinos de la máquina |

Los ajustes de cámara se imprimen en consola con el valor que el driver aceptó realmente.

---

## 3. Arquitectura y flujo de visión

```
Cámara (DirectShow, 1280x720)
  │
  ├─ cuadro BGR
  │    ├─ medir tinte azul sobre el cuadro A COLOR  → luzAzulPista
  │    └─ forzar blanco y negro (CAMARA_SIEMPRE_BLANCO_Y_NEGRO)
  │
  ├─ resize a 640x640 (tamaño de entrada del modelo)
  ├─ filtro mediano 3x3 (grano del sensor)
  ├─ si luzAzulPista: gamma 0.65 igual en los 3 canales (LUT)
  │
  ├─ YOLOv11 ONNX Runtime (CUDA / RTX 3050)
  ├─ NMS por clase
  ├─ filtros de plausibilidad (pino / bola / barra)
  │
  ├─ ValidadorPinos: un pino cuenta tras 0.5 s de detección continua
  ├─ SeguimientoTiros: caída estable → puntos; barra → fin de tiro
  └─ Marcador + interfaz (tablero fullscreen + HUD de cámara)
```

### Clases del modelo

| ID | Clase | Uso |
|---|---|---|
| 0 | Bola | Arma el tiro; confirma canaleta |
| 1 | Pino / bolo | Conteo y caída |
| 2 | Barra barredora | Apoyo; la señal principal es el movimiento |

### Detección de la barra

La barra se detecta principalmente **por movimiento** entre cuadros en la imagen B/N
(`DetectorBarra`): busca una banda horizontal ancha y plana en la zona de la pista, con
movimiento dominante y geometría de barra. La clase 2 de la IA solo se acepta si la caja
parece una barra real (`barraIAPlausible`). El detector de color (rayas magenta / cuerpo
azul) queda como camino alternativo para cámaras en color, pero **no se usa** con la
cámara forzada a B/N.

### Filtros de plausibilidad

- **Pino:** relación de aspecto 1.9–7.0, ancho 1–22 % del cuadro, alto 9–82 %, no puede ser
  ancho y alto a la vez (fusión de varios pinos), y su base debe estar por debajo del 39 %
  del alto (los pinos traseros quedan cerca de ese límite).
- **Bola:** relación de aspecto 0.55–1.80, tamaño mínimo 0.8 %, máximo 35 % de ancho / 55 %
  de alto.
- **Barra IA:** geometría de banda horizontal que cruza la pista.

Estos filtros eliminan “pinos fantasma” sobre la pista vacía o la máquina, pero también
pueden descartar un pino real si la cámara se mueve o la caja sale deformada.

---

## 4. Decisiones de diseño y trade-offs (leer antes de cambiar)

### 4.1 Los puntos se registran al caer, no al pasar la barra

La barra **no** es el disparador de los puntos. El seguimiento espera a que el conteo baje
y se mantenga estable (`MS_ESTABLE_CAIDA = 1200 ms`) y registra en ese momento. La barra
solo confirma que el tiro terminó y permite avanzar el turno.

La **canaleta** (0 pinos) es la excepción: no hay caída que detectar, así que se registra
al confirmar la barra, y solo si se vio la bola.

### 4.2 Pausa de 14 s después de cada tiro

`MS_PAUSA_MAQUINA = 14000`. Durante la pausa:

- **no** se actualiza el validador de pinos (la máquina baja pinos y el conteo caería a 0),
- **sí** se sigue procesando la barra, para no perder el cambio de tiro.

La pausa se aplica después de **cada tiro registrado**, incluida la canaleta.

### 4.3 Pausa del primer tiro: 2 s desde la última bola

En el primer tiro, la primera vez que se ve la barra se inicia la pausa de 14 s, pero solo
si pasaron **más de 2 s desde la última bola** (`(ahora - ultimaBolaAppMs) > 2000`).

Con 1 s, la barra podía aparecer mientras los pinos todavía estaban cayendo y la pausa
congelaba el conteo antes de registrar la caída (tiro contado como 0). Con 2 s la caída ya
se registró (`MS_ESTABLE_CAIDA`).

Si aun así la pausa empieza con un tiro armado sin registrar y la barra no llega a cerrarlo,
**al terminar la pausa el tiro se registra** con la foto tomada antes del barrido
(`registroAlReanudar()`), y no se abre otra pausa. Antes ese tiro se borraba sin aviso.
Si la bola aparece **durante** la pausa (2+ cuadros), la consola y el HUD avisan que ese tiro
no se cuenta solo y hay que ingresarlo con el teclado.

### 4.4 Segundo tiro: el cache del primero es un tope

Después del primer tiro se guarda en `CachePrimerTiro` (`marcador.h`) lo que dejó el tiro
(1–9 en tiro abierto), con `registrarConCache()`. Antes de anotarlo se confirma el cambio de
turno pendiente, así el cache queda con el **jugador que tiró** aunque la barra no se haya
visto (antes quedaba con el jugador anterior). También se anota en los tiros manuales. En el segundo tiro del **mismo jugador y frame** ese valor es el
**tope** de pinos en pie, no la base del cálculo: los caídos se miden igual que en cualquier
tiro (§4.5). El cache se invalida al cambiar de jugador/frame o al terminar el segundo tiro.

### 4.5 Caídos = pinos vistos antes − pinos vistos después (Boliche-2)

Los caídos se calculan **siempre con lo que la IA ve**, antes y después del tiro:

```
baseMedida = min(vistosRack_, pinosAntes_)
caidos     = baseMedida - enPieVisto
```

- `vistosRack_`: máximo de pinos confirmados vistos desde el último tiro, medido con la
  ventana `MS_RACK` (los parpadeos de la IA no lo bajan). Se reinicia al terminar la pausa de
  acomodo y tras registrar un tiro.
- `pinosAntes_`: **tope** según las reglas (10 en rack nuevo, cache del primer tiro, rack).
  Evita contar pinos fantasma de más.
- La misma fórmula se usa en el registro por caída y en el cierre por barra.

**Por qué se cambió:** antes la base se suponía (10 si se veían ≥5 pinos, o el cache) pero el
"después" era lo que se veía. Cada pino que la IA no detecta se contaba como derribado:
IA ve 7/10 y cae 1 → registraba 4; IA ve 9/10, caen 9 y el décimo queda oculto → strike
(caso F1 de §8.4); cache 4, IA ve 3, cae 1 → registraba 2. `tests/test_reglas.cpp` reproduce
estos casos.

**Costo conocido:** si la IA no ve un pino y ese pino **sí** cae, no se cuenta (IA ve 9/10 y
caen los 10 → registra 9). Con lo que ve la cámara ese caso es idéntico a "cayeron 9 y el
décimo sigue en pie oculto". Se prioriza **no inventar puntos**; el operador corrige con el
teclado. La solución real sigue siendo mejorar la detección.

### 4.6 Luz azul: medir en color, corregir con gamma

La cámara se fuerza a blanco y negro, así que el tinte azul **no existe** en la imagen que
ve el detector. Por eso el tinte se mide sobre el cuadro **a color**, antes de convertir:

```
luzAzulPista = (B > 1.12 * max(1, (G+R)/2)) && (B - (G+R)/2 > 6)
```

Si hay luz azul, `prepararParaIA()` aplica **gamma 0.65** con una LUT, igual en los tres
canales. El fondo oscuro recupera detalle y los pinos blancos no se lavan (255 sigue 255).

- El filtro mediano 3×3 es permanente (sube la confianza de los pinos traseros).
- **No** se usa CLAHE ni sharpen: en las pruebas fueron iguales o peores.
- La ventana de cámara tiene su propio realce (`realzarVistaAzul`): gamma 0.65 en G/R y 0.75
  en B, solo para la vista. No toca la imagen que va al detector.
- La corrección de balance de blancos/CLAHE que queda en `prepararParaIA()` solo se activa
  si la imagen de entrada ya tiene tinte azul; con la cámara B/N no se ejecuta. No la actives
  sin medir.

### 4.7 Umbrales

| Clase | Normal | “Luz azul” (si la imagen de entrada es azul) |
|---|---|---|
| Bola | 0.08 | 0.38 |
| Pino | 0.40 (antes 0.45) | 0.32 |
| Barra | 0.45 | 0.38 |

En el código actual el flag `luzAzul` que llega al detector es siempre `false` (no se
asigna en ningún punto); el tinte se mide aparte (`luzAzulPista`) solo para la gamma. Los
umbrales “de luz azul” quedan como camino alternativo si algún día se activa ese flag.

### 4.8 NMS por clase

El NMS se hace **por clase**. Si fuera global, la caja de la bola podría eliminar la de un
pino y se contarían menos pinos.

### 4.9 Reglas de puntuación

- **Strike:** 10 + los dos tiros siguientes.
- **Spare:** 10 + **un** tiro siguiente. (Este era un bug: sumaba dos; corregido.)
- **Frame abierto:** suma los dos tiros.
- **10.º frame:** implementado con las reglas de tiros extra; no validado con video real.
- El total mostrado es el último frame **cerrado**; un frame con bonus pendiente no suma
  hasta que se conoce el tiro siguiente. Por eso el tablero puede mostrar 20 → 40 → 60
  aunque los pinos ya estén registrados.

### 4.10 Registro y avance de turno

- **Boliche-2:** `registrarConCache()` registra y **pasa el turno en el mismo momento** (si el
  frame se completó pasa al siguiente jugador; si no, sigue el mismo). Antes el turno esperaba a
  la barra y, si no se veía, el tablero marcaba el frame siguiente del mismo jugador hasta el
  próximo tiro. La barra queda como apoyo interno del seguimiento.
- `BowlingGame::registrarPuntos()` registra el tiro pero **no avanza** el turno; deja
  `cambioPendiente_ = true`.
- `confirmarCambioTurno()` avanza al siguiente jugador si el frame se completó, o deja al
  mismo jugador para el segundo tiro.
- La barra llama a `confirmarCambioTurno()`.
- La función libre `registrarPuntos(juego, ...)` **auto-confirma** un cambio pendiente antes
  de registrar, para no perder el tiro nuevo si la barra no se vio.
- **Conteo imposible** (p. ej. 7 en el primer tiro y la visión dice que cayeron 5): se
  **descarta**, no se ajusta al máximo (antes fabricaba spares/strikes). La consola y el HUD de
  la cámara muestran `Conteo imposible: ... Ingresa el tiro con el teclado`. La pausa de 14 s
  se aplica igual, porque el tiro sí ocurrió. Las teclas `0`–`9`/`T` con un valor imposible
  también se rechazan con un mensaje.

### 4.11 Canaleta

La canaleta se registra al confirmar la barra solo si:

- la bola armó el tiro (`tiroEnCurso_`),
- se vio la bola (`bolaVista_`),
- no cayó ningún pino.

Si la bola no se detecta (por ejemplo, un tiro que falla y la máquina barre el pino), la
canaleta no se registra y el frame puede quedar abierto. La app evita contar un spare falso,
pero no cierra el frame por un barrido sin bola. Es un caso límite conocido (video 1839).

### 4.12 Tiros manuales

Las teclas `0`–`9`/`T` registran el tiro, avanzan el turno, actualizan el cache y llaman a
`SeguimientoTiros::tiroManual()`: el tiro que la visión tuviera armado o una caída sin
estabilizar se olvidan, para que la cámara **no registre el mismo tiro otra vez**. El tiro
manual no abre la pausa de 14 s.

`C` corrige el **último tiro registrado** (de cualquier jugador; nadie tiró después). Tras `C`
el HUD muestra el valor actual y espera el nuevo (`0`–`9`, `T` = 10). Se validan las reglas del
frame con el valor nuevo (`BowlingGame::corregirUltimoTiro`) y se ajusta el turno: un strike
falso 10 → 9 devuelve el turno al mismo jugador para su segundo tiro; 7 → 10 cierra el frame y
pasa al siguiente. También se actualizan el cache del primer tiro y el tope de la visión.

`R` pregunta si la partida nueva es con jugadores nuevos (`S` abre otra vez la configuración, `N` mismos jugadores) y reinicia la partida; además limpia el validador de pinos, el detector de barra, la
última bola y los avisos.

### 4.13 Tiro sin bola detectada (Boliche-2)

Si la IA no ve la bola pero el conteo baja de golpe tras un rack estable (**2 o más pinos**) y
se queda quieto `MS_ESTABLE_SIN_BOLA = 1500 ms` sin barra, se registra en ese momento con la
regla de §4.5. Un solo pino que deja de verse sin bola puede ser un parpadeo: ese caso sigue
esperando a la barra.

Si el tiro sin bola se cierra con la barra, la foto de "lo que quedaba" es el **último conteo
quieto 600 ms** (`ultimoEstable_`), no lo que se ve al detectar la barra: la barra puede tapar
los pinos unos cuadros antes de ser detectada y la IA puede ver pinos de la máquina.
Caso real (04/12, jugador b): caen 6, quedan 4, la bola no se detecta; la barra tapa los pinos
y aparece un pino de la máquina → se registraban **9**. Ahora: **6**.

### 4.13b Ventana bola → caída: tiro nulo y ciclo de la máquina (Boliche-2)

Tras un tiro nulo la máquina igual hace su ciclo (baja el deck, levanta los pinos, pasa la
barra): para la cámara los pinos "desaparecen" con el tiro en curso y antes se contaba strike.
Caso real (04/12, jugador d, frame 2): nulo registrado como **X** y el segundo tiro (7) quedó en
la ficha del jugador siguiente.

Regla: con la bola en juego, una caída solo cuenta si **empieza** dentro de
`MS_VENTANA_BOLA_CAIDA = 2500 ms` desde la última bola confirmada. Si empieza después, es la
máquina: el tiro se registra como **0** (`[caida tardia: la maquina, tiro nulo]` en consola).
Aplica al registro por caída, al cierre por barra y al registro al terminar la pausa.
Costo: un pino que "baila" y cae solo más de 2.5 s después de la bola, sin que cayera ningún
otro antes, no cuenta. Ajustar el valor con videos si hace falta.

### 4.13c Aviso para los jugadores: ESPERE / TU TURNO (Boliche-2, ajustado en version-de-pruebas-3)

`CalculadorAviso` (`interfaz/aviso_pista.h`) decide un aviso que se dibuja en el **tablero**
y en la ventana de la cámara (allí siempre como banda inferior). En el tablero la franja de
la banda queda **reservada**: el marcador se escala y centra en el espacio de arriba, así
ninguna banda lo tapa (`altoBandaAviso`).

| Estado | Cuándo | Cómo se ve |
|---|---|---|
| ESPERE (rojo) | pausa de acomodo, barra a la vista o pinos aún no quietos | banda abajo con cuenta regresiva de la pausa |
| TU TURNO: NOMBRE (verde) | sin pausa ni barra y pinos quietos 1 s (o 4 s tras la pausa aunque no se vean) | grande 2 s, luego banda abajo |
| TIRO EN CURSO (azul) | la bola armó el tiro | banda abajo |

Encima de eso, `componerAviso` aplica estas prioridades:

1. **Confirmación de `R` / `ESC`** (banda morada): "Presiona R otra vez para reiniciar la
   partida" / "Presiona ESC otra vez para salir". Hay que repetir la tecla en 3 s
   (`ConfirmacionTecla`); otra tecla o el tiempo cancelan. `ESC` dentro de la corrección
   (`C`) sigue cancelando la corrección sin pedir confirmación.
2. **Resultado del tiro** (grande, 2 s, `MS_RESULTADO`) al registrar por visión o teclado:
   "STRIKE!" (dorado), "SPARE!" (verde) o "N PINOS" (azul). `tipoUltimoTiro` cuenta los
   pinos en pie antes del tiro (en el frame 10 el rack se repone): 0 y luego 10 es spare.
3. **REVISANDO TIRO...** (banda naranja) en lugar de ESPERE cuando hay un tiro dudoso
   (conteo imposible descartado o bola durante la pausa); el frame en curso del jugador
   actual se resalta en naranja en el tablero. Si ya toca tirar, se ve TU TURNO / TIRO EN
   CURSO y la casilla sigue resaltada. Se quita al capturar el tiro con el teclado, al
   corregir con `C`, al registrarse el siguiente tiro o con `R`.
4. ESPERE / TU TURNO / TIRO EN CURSO.

Cada cambio se sostiene 1 s antes de mostrarse (la barra se detecta a ratos), salvo el inicio
de la pausa y el tiro en curso, que son inmediatos. Las fuentes de OpenCV no tienen acentos ni
`¡`, por eso los textos van sin ellos.

### 4.13e Tablero rediseñado (version-de-pruebas-3)

`interfaz/tablero.cpp` dibuja el tablero fullscreen (el diseño anterior queda en
`VentanasJuego::mostrarTableroAnterior`):

- **Encabezado:** `logo.png` (se copia junto al ejecutable) a la izquierda y, a la derecha, la
  hora y la fecha reales de la PC ("14:27" / "Sabado 5 dic"; sin acentos por Hershey).
- **Franja de aviso** bajo el encabezado, con "Frame F - Tiro T" a la derecha: ESPERE (rojo),
  TU TURNO (verde), TIRO EN CURSO (azul), REVISANDO (naranja), confirmación R/ESC (morado) y el
  resultado. TU TURNO (2 s) y STRIKE / SPARE / N PINOS (2 s) además salen grandes al centro.
- **Tabla:** la fila en turno es 1.4 veces más alta, más brillante, con barra lima, nombre
  grande y "EN TURNO"; las demás van apagadas. Strikes en caja lima. Junto a cada total, el
  **puesto** (1°, 2°...; empates comparten puesto; el 1° relleno).
- **Pie:** triángulo de pinos visto desde el jugador (7-8-9-10 atrás, el 1 al frente; en pie =
  blanco con borde lima, caído = solo contorno), "cayeron N" (último tiro) y "N pinos en pie".
- **Diagrama de pinos (`vision/mapa_pinos.h`):** la IA no numera los pinos. `MapaPinos` aprende
  solo la posición de cada uno cuando ve los 10 quietos 1.5 s (base de la caja) y después asigna
  cada pino en pie al lugar más cercano. La cámara ve el rack de frente, como el jugador:
  `MAPA_PINOS_ATRAS_ARRIBA = true` (fila 7-8-9-10 arriba en la imagen) y
  `MAPA_PINOS_ESPEJO = false` (pino 7 a la izquierda), en configuracion.h. Si el diagrama sale
  volteado de arriba a abajo se cambia el primero; de izquierda a derecha, el segundo. Hasta aprender, los
  círculos salen en gris. No se actualiza durante la pausa de acomodo.
- **Nombres:** en la configuración solo se aceptan letras A-Z (sin espacios, números, ñ ni
  acentos), máximo 10.
### 4.13d Canaleta (0 pinos) sin bola vista (Boliche-2)

Antes un 0 solo se registraba si la IA veía la bola en 2+ cuadros seguidos; en la canaleta la
bola pasa rápido o va tapada, la barra bajaba con `Barrido sin tiro` y el tiro se perdía (el
siguiente tiro se contaba como el primero). Ahora:

- **Ciclo de barra sin bola = 0.** La máquina solo baja la barra si pasó una bola. Si la barra
  se confirma (3 detecciones en 1.2 s), no cayó ningún pino y la escena estaba lista al llegar
  la barra (rack quieto 1.5 s y nada registrado, pausa ni tiro manual en los últimos
  `MS_ESCENA_LISTA` = 3 s), se registra 0 con aviso en el HUD ("si no hubo tiro, corrige
  con C"). Una barra suelta (1–2 cuadros), la barra al arrancar la app o justo tras la pausa
  no registran.
- **Barrido sin tiro no es caída.** Si una barra no cierra ningún tiro, se olvida la última
  medida: el hueco que deja al irse ya no se registra como tiro sin bola (registraba 3 en vez
  de 0 en un 2.º tiro).
- **Cierre rápido en el 2.º tiro.** Con la bola fuera de escena 1.2 s y el conteo quieto, basta
  una detección de barra aunque los pinos sigan a la vista.

### 4.13f Los 10 desaparecen sin bola: la barra manda (interfaz-pro)

Con bola oscura la IA no ve la bola. Tras una canaleta la máquina levanta el rack completo y el
conteo pasa de 10 a 0: antes eso se registraba como strike. César (0b648eb) dejó de registrarlo
en el momento, pero la barra seguía contando 10 si llegaba con los pinos todavía arriba, y si
llegaba justo al remontar (o no se detectaba) el tiro no se apuntaba y el siguiente se corría al
1.er tiro. Ahora:

- **Se congela en 0.** Si los 10 desaparecen sin bola y el 0 se mantiene 0.6 s, el tiro queda
  marcado como 0. Lo que pase después (pinos arriba, rack que vuelve) es de la máquina.
- **La barra lo cierra.** Con una sola detección de barra se registra 0 y se confirma el cambio
  de tiro, llegue con los pinos arriba o ya montados.
- **Respaldo sin barra.** Si la barra no se detecta en `MS_RACK_LEVANTADO_SIN_BARRA` = 7 s, se
  registra 0 igual para que el frame no se corra.
- Si se ve la bola, decide el tiro normal (un strike con bola vista sigue valiendo 10). Un
  strike real con bola invisible queda en 0: se corrige con `C`.
- **Lo que cayó antes del levante se respeta.** Si antes de llegar a 0 el conteo se quedó quieto
  0.6 s en 1–9 (p. ej. tiro de 8 sin bola y la máquina levanta los 2 antes de 1.5 s), se
  congela ese tiro (8), no 0.
- **Sin frame fantasma.** Si la pausa de acomodo termina sin ver la barra del tiro y la barra
  aparece después sin bola ni caída, solo confirma el cambio de tiro: ya no registra un 0 que
  cerraba el frame (8 + 0).
- **2.º tiro en 0 solo con rack nuevo.** En el 2.º tiro, una barra sin caída (con o sin bola)
  ya no apunta 0 al instante: un parpadeo de la barra o una bola fantasma cerraban el frame. El 0
  se apunta cuando, después de esa barra, la máquina pone el rack nuevo (≥7 pinos y 3 más de
  los esperados, quieto 1.5 s, dentro de 25 s). Si cayeron pinos, se registran como siempre.
- **Tecla `Z` (repetir tiro).** Si aun así se cuela un tiro fantasma, `Z` lo borra y el turno
  vuelve a ese jugador y tiro.

### 4.14 Verificación del primer tiro tras el acomodo (Boliche-2)

Al terminar la pausa tras un primer tiro abierto (1–9 en pie esperados), la máquina ya bajó
los pinos que quedaron. `VerificadorAcomodo` espera un conteo quieto 1.5 s (sin bola, barra
ni tiro en curso; se abandona a los 10 s). Si se ven **más** pinos de los esperados, el primer
tiro se corrige **hacia abajo**: `10 − vistos` (`BowlingGame::corregirPrimerTiro`), con aviso en
consola y HUD. Si se ven menos, solo se avisa en consola (lo normal es que la IA no vea algún
pino). No aplica a un strike: tras un strike la máquina pone un rack nuevo.

### 4.15 Confirmación de la barra

- Normalmente: **3 detecciones** de barra dentro de una ventana de **1.2 s**.
- Cierre rápido: **1 detección** si el tiro está en curso o ya hay puntos registrados, los
  pinos no se ven (o la pausa de pinos está activa) y el conteo lleva **1.2 s** quieto.
- Si pasan más de **8 s** desde que se registraron los puntos y la barra sigue a la vista,
  se rearma el cierre para no bloquear los tiros siguientes.
- Tras un barrido sin tiro hay un enfriamiento de **900 ms**.

---

## 5. Constantes y tiempos

### `configuracion.h`

| Constante | Valor | Significado |
|---|---:|---|
| `NMS_THRESHOLD` | 0.4 | IoU del NMS por clase |
| `PROCESAR_CADA_N_CUADROS` | 1 | Inferencia en cada cuadro (GPU) |
| `CLASES` | 3 | bola, pino, barra |
| `UMBRAL_BOLA` | 0.08 | Bola (normal) |
| `UMBRAL_BOLO` | 0.40 | Pino (normal; en version-4 bajó de 0.45 por el reflejo en el pino 1) |
| `UMBRAL_BARRA` | 0.45 | Barra (normal) |
| `CAMARA_SIEMPRE_BLANCO_Y_NEGRO` | `true` | Fuerza B/N |
| `CUADROS_BARRA` | 3 | Detecciones para confirmar barrido |
| `MS_VENTANA_BARRA` | 1200 | Ventana para juntar detecciones |
| `MS_FIN_BARRIDO` | 600 | Sin barra: barrido terminado |
| `MS_CONGELAR_CONTEO` | 2000 | No actualizar conteo con barra reciente |
| `MS_PAUSA_MAQUINA` | 14000 | Pausa de acomodo tras cada tiro |
| `MS_ESTABLE_CAIDA` | 1200 | Caída estable antes de registrar |
| `MS_CAIDA` | 450 | Pino sin verse: se considera caído |
| `MS_RACK` | 1200 | Ventana para medir el rack en pie |
| `MIN_JUGADORES` | 4 | Mínimo de la interfaz |
| `MAX_JUGADORES` | 8 | Máximo de la interfaz |

### `vision/seguimiento_tiros.h`

| Constante | Valor | Significado |
|---|---:|---|
| `MS_POST_BOLA` | 1200 | Bola fuera para cerrar canaleta |
| `MS_ENFRIAMIENTO` | 900 | Respiro tras barrido sin tiro |
| `MS_REARME_RACK` | 800 | Reservado; hoy no se usa en el `.cpp` |
| `MS_MAX_BARRIDO` | 8000 | Barra a la vista: rearmar cierre |
| `MS_BOLA_VIGENTE` | 12000 | Una bola vieja no arma tiro |
| `MS_BOLA_CONTINUIDAD` | 400 | Hueco máximo entre detecciones de bola |
| `CUADROS_BOLA` | 2 | Cuadros para armar tiro |
| `MS_TIRO_POR_CAIDA` | 10000 | Caída sin bola atribuible a tiro |
| `MS_RACK_ESTABLE` | 1500 | Rack estable para fijar base |

### `vision/validador_pinos.h`

| Constante | Valor | Significado |
|---|---:|---|
| `MS_VALIDACION` | 500 | 0.5 s para dar un pino por bueno |
| `MS_PERDIDA` | 1300 | Tolerancia normal sin verlo |
| `MS_PERDIDA_CANDIDATO` | 1200 | Candidato sin confirmar |
| `MS_HUECO` | 700 | Hueco máximo para seguir validando |
| `MS_CAIDA_TIRO` | 250 | Tolerancia corta con tiro en curso |

**Regla:** si cambias un tiempo, vuelve a correr el video nuevo y el 1848. No cambies dos
tiempos a la vez; los efectos se mezclan.

---

## 6. Estructura del repositorio

```
BOLICHEIA/
├─ main.cpp                     # entrada: procesarVideo()
├─ aplicacion/
│  ├─ aplicacion.cpp/.h         # bucle principal, cámara, estado, pausas, cache, debug
├─ vision/
│  ├─ detector_yolo.cpp/.h      # sesión ONNX Runtime, CUDA, decode, NMS
│  ├─ preprocesado.cpp/.h       # B/N, tinte azul, mediana, gamma, filtros, barra color
│  ├─ detector_barra.cpp/.h     # barra por movimiento entre cuadros
│  ├─ validador_pinos.cpp/.h    # validación temporal de pinos
│  ├─ seguimiento_tiros.cpp/.h  # máquina de estados del tiro, caída, barra, canaleta
│  └─ tipos.h                   # struct Deteccion
├─ interfaz/
│  ├─ interfaz.cpp/.h           # reparto de monitores, configuración, tablero, HUD
├─ marcador.cpp/.h              # reglas de bolos, puntuación, dibujo del marcador
├─ configuracion.h              # umbrales y tiempos globales
├─ CMakeLists.txt               # build, DLLs, modelo, logo
├─ bolos.onnx                   # modelo YOLOv11 (clases 0/1/2)
├─ logo.png                     # banner del evento (se copia junto al .exe; el pie del tablero se dibuja por código)
└─ cmake-build-debug/           # build local (ignorado por git)
```

### Dónde tocar según el cambio

| Si quieres cambiar… | Toca… | Y revisa… |
|---|---|---|
| Umbrales/tiempos globales | `configuracion.h` | README §5, replay |
| Lógica de tiro/caída/barra | `vision/seguimiento_tiros.*` | tests/replay, video nuevo |
| Detección/preprocesado | `vision/preprocesado.*`, `detector_yolo.*` | medición de pinos, video 480p |
| Barra por movimiento | `vision/detector_barra.*` | videos con barra rápida |
| Validación de pinos | `vision/validador_pinos.*` | pinos traseros, parpadeos |
| Puntuación/reglas | `marcador.cpp` | spare/strike, 10.º frame |
| Interfaz/tablero | `interfaz/interfaz.cpp`, `marcador.cpp` | 4–8 jugadores, fullscreen |
| Cámara/conexión | `aplicacion/aplicacion.cpp` | reconexión, DSHOW, variables |
| Pausas/cache | `aplicacion/aplicacion.cpp` | §4.2–4.5 |

> Los `.obj` de la raíz (`marcador.obj`, `detector_yolo.obj`, etc.) son artefactos viejos
> de compilación; **ya no están versionados** (commit `666e12f`: `git rm --cached` + `*.obj`
> y `replay_frames/` agregados al `.gitignore`). Siguen en disco, no los uses como fuente.
> Lo mismo aplica a `replay_frames/` (19 JPEG de validación), que ahora se regenera en cada
> corrida del replay.

---

## 7. Compilación y ejecución

### Requisitos

- Windows 10/11, Visual Studio 2022 con C++ (v143) y CMake ≥ 3.22.
- OpenCV 4.14 en `C:/opencv/build` (el `CMakeLists.txt` usa esa ruta).
- ONNX Runtime GPU CUDA 12 en:
  `C:/ort/onnxruntime/onnxruntime-win-x64-gpu_cuda12-1.31.0`
- DLLs de CUDA/cuBLAS/cuDNN en `C:/ort/cuda/bin` (no se copian: se cargan con
  `SetDllDirectory`).
- GPU NVIDIA (el proyecto se probó en una RTX 3050). Si no hay CUDA, el detector cae a CPU.
- `bolos.onnx` en la raíz del repo.

Si cambias de máquina, ajusta en `CMakeLists.txt`:

```cmake
set(OpenCV_DIR "C:/opencv/build")
set(ORT_ROOT "C:/ort/onnxruntime/onnxruntime-win-x64-gpu_cuda12-1.31.0")
set(CUDA_BIN_DIR "C:/ort/cuda/bin")
```

### Build

Con CLion: abrir la carpeta del proyecto, configurar el toolchain MSVC y compilar el target
`Boliche_inteligente`.

Por consola (Visual Studio Developer Prompt):

```bat
cmake -S . -B cmake-build-debug -G "Visual Studio 17 2022" -A x64
cmake --build cmake-build-debug --config Debug
```

El `POST_BUILD` copia junto al `.exe`:

- `opencv_world*.dll` y `opencv_videoio_ffmpeg*.dll`,
- `onnxruntime.dll`, `onnxruntime_providers_cuda.dll`, `onnxruntime_providers_shared.dll`,
- `logo.png`.

Las DLL grandes de CUDA/cuDNN (~1.6 GB) **no** se copian; se localizan en runtime.

### Ejecución

```bat
cd cmake-build-debug
Boliche_inteligente.exe
```

La ruta del modelo se pasa como definición de compilación (`BOLICHE_MODEL_PATH`), así que
no depende del directorio de trabajo. `logo.png` se copia junto al ejecutable, pero hoy el
código no lo carga: el pie del tablero (turno, pinos en pie, último tiro) se dibuja con
OpenCV en `marcador.cpp`.

### Build rápido usado en el desarrollo

```bat
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
cmake --build "C:\Users\anton\Desktop\BOLICHEIA\cmake-build-debug"
```

---

## 8. Validación y resultados actuales

### 8.1 Video nuevo con luz azul

Archivo: `WIN 20261118 17 48 51 Pro.mp4`
- 854×480, 30 fps, 48 min.
- Pista con luces LED azules, pinos con cuerda, cámara en el foso.
- La barra/cortina pasa frente al lente justo después del impacto.

Segmento analizado: **33:30–48:04** (clip de 26 215 cuadros a 30 fps; el replay procesa
1 de cada 2, ≈15 fps efectivos).
Resultado del replay:

| Frame | Tiro 1 | Tiro 2 | Resultado |
|---|---:|---:|---|
| F1 | 10 | — | Strike |
| F2 | 9 | 1 | Spare |
| F3 | 10 | — | Strike |
| F4 | 9 | 1 | Spare |

- **6 PUNTOS**, **6 TURNOS**, **4 PAUSAS** por barra.
- Pausas de 14 s verificadas:
  - PUNTOS 91.27 → siguiente conteo 105.80
  - PUNTOS 142.33 → 156.87
  - Pausa por barra 113.40 → 127.93
- En el clip de 3 min la pausa del primer tiro ya no se adelanta a los puntos
  (PUNTOS 8.10 → pausa 25.07; la barra apareció después).

**Detección con gamma:** en 48 cuadros, sin gamma 2.27 pinos/cuadro (máx. 6); con gamma
2.60 (máx. 7). Mejor en 15 cuadros, igual en 33, peor en 0. Un rack lleno en un solo cuadro
solo se ve 6–7/10: es el límite del modelo a 480p.

### 8.2 Bug de scoring corregido

`marcador.cpp` sumaba **dos** tiros después de un spare:

```cpp
// Antes (mal):
acumulado += 10 + todos[idx + 2] + todos[idx + 3];

// Ahora:
acumulado += 10 + todos[idx + 2];
```

Totales del video nuevo:

| Momento | Antes | Ahora |
|---|---:|---:|
| Tras F2 (spare) | 20 | 20 |
| Tras F3 (strike) | 20 | **40** |
| Tras F4, tiro 1 (9) | 49 | 40 (F3 pendiente) |
| Tras F4, tiro 2 (1) | 69 | **60** |

### 8.3 Regresión 1080p con luz blanca

Archivo: `WIN_20261113_18_48_00_Pro.mp4` (1080p, luz blanca).

Resultado con el binario actual:

```
10  →  9 + 1  →  10  →  6 + 3     total 68
```

Es el resultado correcto (strike, spare, strike, frame abierto de 9). Esta pasada valida el
scorer y el avance de turno con el código actual.

### 8.4 Fallo conocido: F1 contó 10 en vez de 9

En el video nuevo, F1 dejó **1 pino en pie** (visible entre 33:37.25 y 33:38.75; la máquina
lo sube a las 33:39). La app contó **10** (strike) porque YOLO **nunca detectó** ese pino:

- 0 detecciones incluso con gamma, CLAHE, sharpen y recortes 0.8/0.65/0.55.
- Es límite del modelo/resolución 480p + oclusión por pinos caídos y barra, no de la lógica.

Consecuencia: el total de F1 queda 1 punto arriba. **Nota (Boliche-2):** el strike salía porque la base se
suponía en 10; con la base medida (§4.5) este caso registra 9. No hay cambio de lógica que recupere un
pino que el modelo no ve; hace falta más resolución, otro modelo o entrenar con esa vista.

### 8.5 Inestabilidad a 480p

El conteo de pinos varía entre pasadas (por ejemplo, una pasada de 3 min contó 10 y 3 donde
otra contó 9+1). La lógica es estable; la visión a 480p es el cuello de botella. No ajustes
tiempos para “arreglar” una pasada: mide varias y prioriza no inventar puntos.

### 8.6 Caso 1839: segundo tiro no detectado

En `WIN_20261113_18_39_19_Pro.mp4` se registró el primer tiro (9 pinos) y el segundo tiro
(una bola que falló; la máquina barrió el pino) **no** se registró como canaleta: la bola no
armó el tiro. No se contó de más, pero el frame quedó abierto. Es un caso límite del
requisito “solo la bola sola cierra canaleta”.

### 8.7 Cómo reproducir la validación

1. Compilar la app.
2. Usar el harness externo `replay_partida.exe` (no está en el repo) con el clip
   `juego_1748.mp4` (33:30–48:04 del video nuevo) y paso 2:

   ```bat
   replay_partida.exe "ruta\juego_1748.mp4" 2
   ```

   Ejecutarlo desde la raíz del repo con OpenCV, CUDA y ONNX Runtime en el `PATH`.
3. Revisar en el log:

   ```
   PUNTOS ok=1 caidos=...
   TURNO confirmado -> ...
   PAUSA por barra (primer tiro)
   TABLERO ... total ...
   ```

4. Para la regresión 1080p, repetir con `WIN_20261113_18_48_00_Pro.mp4` y comprobar
   `10 / 9+1 / 10 / 6+3 → 68`.

### 8.8 Pruebas de reglas (`test_reglas`)

Target CMake aparte (no forma parte de la app), solo necesita OpenCV:

```bat
cmake --build cmake-build-debug --target test_reglas
cmake-build-debug\test_reglas.exe
```

Simula tiros cuadro a cuadro sobre `SeguimientoTiros` (IA ve 10/10, 7/10, 9/10, segundo tiro
con cache, parpadeos, canaleta, cierre por barra) y partidas completas del marcador (300, 190,
0, regresión 1848 = 68, conteos imposibles) y casos límite (tiro manual sin doble registro,
tiro pendiente al terminar la pausa, cache con cambio de turno pendiente, tiro sin bola,
barra tardía con pino de la máquina, corrección tras el acomodo). Devuelve 0 si todo pasa. **No sustituye** la
validación con videos (§8.7).

> El harness y los tests viven hoy fuera del repositorio (carpeta temporal de desarrollo).
> Si se quieren versionar, mover `test_seguimiento.cpp` y `replay_partida.cpp` a `tests/` y
> agregar un target CMake aparte, sin incluirlos en el ejecutable de la app.

---

## 9. Limitaciones conocidas y pendientes

1. **Pino superviviente a 480p:** el modelo no lo ve; F1 cuenta 10 en vez de 9.
   - Pendiente: cámara de más resolución, modelo reentrenado con luz azul/480p, o inferencia
     por recortes (los recortes probados no ayudaron).
2. **Conteo inestable a 480p:** el número de pinos detectados varía entre pasadas.
3. **Pinos que la IA no ve:** desde Boliche-2 no cuentan como caídos (§4.5). Si uno de ellos
   cae de verdad, el tiro cuenta de menos (p. ej. 9 en vez de strike). Se priorizó no inventar
   puntos.
4. **Canaleta sin bola detectada:** el frame puede quedar abierto (1839).
5. **Barra por movimiento:** depende de que la cámara esté quieta; al reconectar se reinicia.
6. **10.º frame:** implementado, no validado con video real.
7. **Sin tests en el repo ni CI:** la validación es manual con videos y harness externo.
8. **Validación en pista real pendiente:** los videos son el sustituto actual.

---

## 10. Checklist antes de cambiar código

- [ ] Leer este README, sobre todo §4, §5 y §8.
- [ ] Compilar y confirmar que el binario abre y detecta cámara.
- [ ] Correr el video nuevo (33:30–48:04) y anotar PUNTOS/TURNOS/PAUSAS/totales.
- [ ] Correr la regresión 1848 y confirmar `10 / 9+1 / 10 / 6+3 → 68`.
- [ ] Si tocaste tiempos, cambiar **uno** y volver a medir ambos videos.
- [ ] No cambiar la fórmula del spare (`10 + un tiro`).
- [ ] No activar CLAHE/sharpen sin medir: fueron iguales o peores.
- [ ] Mantener el gamma 0.65 para luz azul y el mediano 3×3.
- [ ] Si cambia el comportamiento, actualizar este README y el changelog.
- [ ] No commitear `cmake-build-*`, `.exe`, `.dll`, `.obj` ni `depuracion/`. Los `.obj` y
      `replay_frames/` ya fueron sacados del índice (`666e12f`); no volver a agregarlos.

---

## 11. Changelog reciente

| Fecha | Cambio |
|---|---|
| 15/12/2026 (b) | **version-cesar.** Ícono del programa (`recursos/boliche.ico`, pino con franjas rojas y bola lima sobre el azul del tablero): va dentro del .exe con `recursos/boliche.rc` (solo Windows) y en las ventanas de tablero, cámara y configuración. `recursos/icono_256.png` es la versión en imagen. |
| 15/12/2026 | **version-cesar.** `R` pregunta "NUEVOS JUGADORES?": `S` = configuración de partida otra vez (cantidad y nombres), `N` = mismos jugadores, `Esc` cancela. |
| 10/12/2026 (g) | **version-cesar.** Dos pistas en una PC con un solo monitor (§2 "Dos pistas"): la Pista 1 abre la Pista 2, tableros a media pantalla, `Tab` cambia la pista activa (marco verde + TECLADO), cada pista con su propia configuración, archivos por pista y clave compartida. Atajos nuevos con clave: `N` renombra la pista y `V` elige la cámara (`interfaz/pista.h`). |
| 10/12/2026 (f) | **hilo-final-version-pendiente.** El tablero ya no abre en fullscreen: abre maximizado en modo ventana (con barra de título) en su monitor. `TABLERO_FULLSCREEN=true` vuelve al fullscreen. |
| 10/12/2026 (e) | **hilo-final-version-pendiente.** Ventanas (Windows): la cámara se queda siempre al fondo (vuelve sola si alguien la activa). La configuración se centra sobre el tablero y queda enlazada a él (ventana propiedad del tablero, siempre encima, el tablero no acepta clics y la configuración recupera el foco) hasta que termina. |
| 10/12/2026 (d) | **hilo-final-version-pendiente.** Jugadores de 1 a 8 (`MIN_JUGADORES=1`). `ESC` en la configuración sigue arrancando con 4 (`JUGADORES_POR_DEFECTO`). Con 1-3 jugadores la tabla del tablero no estira las filas: queda centrada con el alto de fila de 4. |
| 10/12/2026 (c) | **hilo-final-version-pendiente.** Tecla `L` luz azul/blanca (azul = color, blanca = B/N como la estable) e indicador discreto en el tablero. Con luz azul los pinos se guían por las franjas rojas del cuello (`vision/franjas_pinos.h`): cada par de franjas apiladas es un pino en pie; si no tiene caja de la IA se agrega (con ≥3 cuellos de referencia, a la misma altura que ellos y sin pasar de los pinos esperados). En la captura de Aiden la IA tenía 9 cajas y las franjas dieron el 10.º (el que está detrás del 1). |
| 10/12/2026 (b) | **hilo-final-version-pendiente.** Cámara A COLOR (`CAMARA_SIEMPRE_BLANCO_Y_NEGRO=false`). Arreglo: con color la luminancia (`InfoGris::gris`) quedaba vacía y la barra por movimiento no funcionaba; ahora se calcula. La barra por firma de color queda apagada (`BARRA_POR_COLOR=false`) para que "la barra manda" siga igual que en B/N. |
| 10/12/2026 | **hilo-final-version-pendiente.** Diagrama de pinos numerado como la placa del foso (7 8 9 10 / 4 5 6 / 2 3 / 1; en pie rojo con número blanco). Tecla `P` de pausa. Contraseña para todos los atajos (`ClaveAtajos`, `interfaz/clave_atajos.h`). Segundo modelo `pinos.onnx` (exportado de "noboa noboa.pt": YOLOv8n de 1 clase entrenado a color) para los pinos con el cuadro a color; `bolos.onnx` sigue dando bola y barra. `BOLICHEIA_PINOS_COLOR=0` vuelve a `bolos.onnx` para todo. |
| 08/12/2026 | **interfaz-pro.** Los 10 sin bola: la barra manda y el tiro vale 0 con los pinos arriba o montados, respaldo a los 7 s sin barra (§4.13f). Pantalla completa: STRIKE/SPARE, REVISANDO TIRO, doble R/ESC y diagrama de pinos con la orientación del jugador. |
| 05/12/2026 (c) | **Boliche-2, traído a version-de-pruebas-3.** Canaleta sin bola vista: el ciclo de la barra sin caída registra 0; un barrido sin tiro ya no cuenta como caída; cierre con 1 detección de barra en el 2.º tiro (§4.13d). |
| 05/12/2026 (b) | **version-de-pruebas-3.** Tablero rediseñado: logo y reloj, franja de aviso con frame/tiro, fila en turno destacada, puesto por total, diagrama de pinos que aprende las posiciones; nombres solo letras, máx. 10 (§4.13e). |
| 05/12/2026 | **version-de-pruebas-3** (copia de Boliche-2). ESPERE pasa a banda y el marcador reserva su franja; TU TURNO grande 2 s; resultado grande STRIKE / SPARE / N PINOS 2 s; REVISANDO TIRO con casilla naranja; `R` y `ESC` con doble pulsación (§2, §4.13c). |
| 04/12/2026 (f) | **Boliche-2.** El turno pasa al registrar los puntos (ya no espera a la barra); aviso grande ESPERE / TU TURNO / TIRO EN CURSO en tablero y cámara (§4.10, §4.13c). |
| 04/12/2026 (e) | **Boliche-2.** Ventana bola → caída de 2.5 s: una caída que empieza después es la máquina y el tiro cuenta 0 (corrige el strike falso tras un nulo, §4.13b). |
| 04/12/2026 (d) | **Boliche-2.** Tecla `C` para corregir el último tiro, con validación de reglas y ajuste de turno (§4.12). |
| 04/12/2026 (c) | **Boliche-2.** Tiro sin bola registrado al quedar quieto (≥2 pinos); foto estable antes de la barra en tiros sin bola; filtro de base de pino configurable (`BOLICHEIA_PINO_BASE_MIN`); verificación y corrección del primer tiro tras el acomodo (§4.13, §4.14). |
| 04/12/2026 (b) | **Boliche-2.** Tiro manual avisa al seguimiento (sin doble registro); cache del 2.º tiro con el jugador correcto y también en tiros manuales; tiro pendiente se registra al terminar la pausa; `R` reinicia validador y detector de barra; aviso de bola durante la pausa (§4.3, §4.4, §4.12). |
| 04/12/2026 | **Rama Boliche-2.** Caídos = pinos vistos antes − vistos después; el 10 y el cache del primer tiro pasan a ser solo tope (§4.4, §4.5). Conteos imposibles se descartan con aviso en el HUD en vez de ajustarse al máximo (§4.10). Nuevo target `test_reglas` (§8.8). **Pendiente:** revalidar con los videos 1748 y 1848 y el harness. |
| 02/12/2026 | Pruebas de funcionamiento con `WIN 20261118 19 16 18 Pro.mp4` (854×480): 19/19 tiros, 18 cambios de turno, **total 97 verificado** con reglas estándar; pausas ≥14 s en 19/19; 0 descartes en partida (los 69 `ok=0` son post-partida, correcto). Evidencia en `pruebas/INFORME.md`. Limpieza de git: fuera del índice los `.obj` y `replay_frames/` (`666e12f`). |
| 29/11/2026 | Fix del spare (10 + un tiro); totales 49→40 y 69→60. Pausa del primer tiro con 2 s desde la última bola. Gamma 0.65 para luz azul. Cache del tiro 1 para la base del tiro 2. Pausa por barra en el primer tiro. Recompilado y validado con 1848 (68). |
| 27/11/2026 | Corrección de luz azul: el tinte se mide en color antes de B/N; gamma 0.65; mediano 3×3. |
| 22/11/2026 | Ajustes de lógica y tiempos (pausas, barra, validador). |
| 16/11/2026 | Optimización y filtros de plausibilidad. |
| 14/11/2026 | Versión inicial del proyecto. |

---

## 12. Glosario

- **Rack:** conjunto de pinos en pie antes de un tiro.
- **Barra / barredora:** máquina que barre y recoloca los pinos; también confirma el fin del tiro.
- **Canaleta:** tiro en el que no cae ningún pino (0 puntos).
- **Strike:** los 10 pinos en el primer tiro.
- **Spare:** los 10 pinos entre los dos tiros del frame.
- **Frame:** uno de los 10 turnos de cada jugador.
- **Tiro:** cada lanzamiento dentro de un frame.
- **Pausa de acomodo:** 14 s tras un tiro en los que no se cuentan pinos.
- **Validación:** 0.5 s de detección continua para dar un pino por bueno.
- **Tolerancia:** 1.3 s sin ver un pino antes de descartarlo (0.25 s con tiro en curso).

---

*Documento vivo. Si cambias el comportamiento del sistema, actualiza la sección afectada y
el changelog para que la próxima persona (o agente) no tenga que reconstruir el contexto.*

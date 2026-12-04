# rr3_source_code_deconstruided

Código C++ reconstruido a partir de la ingeniería inversa de **Real Racing 3 14.0.1** (biblioteca `libRealRacing3.so`, ARM64 Android).
Reescribe en C++ legible partes del motor gráfico del juego (texturas, shaders, framebuffers) para poder **compilarlo, ejecutarlo y
probar teorías** sobre cómo funciona el original.

> **Estado.** Todo se dedujo leyendo el pseudocódigo que Ghidra genera del binario, no se tiene el código fuente original. El código se
> prueba con dobles de prueba (un OpenGL falso, un renderizador falso…) y con archivos reales del juego, pero **nada está verificado
> contra el binario ejecutándose**. Lo que se dedujo y no se vio directamente está marcado como *inferido* en los comentarios.

## Contenido

| Carpeta | Qué hay |
|---|---|
| `include/rr3/core/` | `Reader` (lector binario seguro) y `hashCString32` (hash de nombres del motor) |
| `include/rr3/render/`, `src/render/` | Reconstrucción del motor gráfico (ver tabla siguiente) |
| `tests/unit/` | Pruebas unitarias. Usan datos sintéticos: **no necesitan** ningún archivo del juego |
| `tools/real_shaders.cpp` | Programa que carga los shaders y las tablas de features **reales** del juego |
| `data/depot/` | Aquí van los archivos que hay que copiar del teléfono (ver más abajo) |

| Clase | Qué reconstruye |
|---|---|
| `TextureGL` | Texturas OpenGL: creación, filtros, repetición, mipmaps, carga desde memoria y textura de error |
| `ShaderGL` | Compilación y enlace de shaders, mensajes de error y caché de binarios de programa |
| `ShaderManager` | Registro de shaders: lectura de archivos cifrados, `//%include`, directivas `//%feature`/`//%precompile`/`//%attributeID` y tabla de *features* por dispositivo |
| `ShaderFeaturesFile` | Formato de los archivos `feats/<dispositivo>.feats` (RC4 + XML) |
| `ShaderFeatureVars` | Las 190 *features* de shader que conoce el motor, en orden |
| `FramebufferGL` | Framebuffers: nueve puntos de adjunto, comprobaciones de tamaño y tipo, FBO adoptados y estado de completitud |
| `RenderbufferGL` | Renderbuffers: formatos de color (tabla del binario), profundidad de 16/24 bits, stencil, profundidad+stencil, MSAA limitado a `GL_MAX_SAMPLES` y renderbuffers adoptados |
| `ZlibInflater` | Adaptador real de descompresión sobre zlib (opcional) |
| `ShaderKey.hpp` | Clave de 64 caracteres con la que el juego cifra sus archivos de shader (constante del binario) |

Las direcciones que aparecen en los comentarios (`0x12d73d4`…) son las de **Ghidra**: dirección virtual del `.so` + `0x100000`.

## Compilar y ejecutar las pruebas

Requisitos: compilador C++20 (GCC, Clang o MSVC) y CMake 3.21 o superior. zlib es opcional (sin él no se construyen `rr3_zlib`,
`rr3_zlib_tests` ni `rr3_real_shaders`).

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Sin CMake, por ejemplo con GCC, cada prueba se compila con sus fuentes:

```
g++ -std=c++20 -Iinclude tests/unit/test_framebuffer.cpp src/render/FramebufferGL.cpp -o test_framebuffer
g++ -std=c++20 -Iinclude tests/unit/test_renderbuffer.cpp src/render/RenderbufferGL.cpp src/render/FramebufferGL.cpp -o test_renderbuffer
g++ -std=c++20 -Iinclude tests/unit/test_shader_manager.cpp src/render/ShaderManager.cpp src/render/ShaderFeaturesFile.cpp \
    src/render/ShaderGL.cpp src/render/TextureGL.cpp src/render/FramebufferGL.cpp -o test_shader_manager
```

## Archivos que hacen falta del teléfono (solo para `rr3_real_shaders`)

El código y las pruebas unitarias funcionan sin ellos. Para comprobar la reconstrucción con datos **reales** necesitas copiar dos
carpetas de la instalación de Real Racing 3 en un teléfono Android:

```
Android/data/com.ea.games.r3_row/files/.depot/
```

(en el almacenamiento interno del teléfono; en algunos Android hay que acceder con un ordenador por USB o con `adb pull`). De esa carpeta
`.depot` copia **estas dos subcarpetas** dentro de `data/depot/` de este proyecto:

```
data/depot/
├── Shaders/    <- .depot/Shaders/  (archivos .vsh, .fsh y de include; están cifrados: XOR con una clave + zlib)
└── feats/      <- .depot/feats/    (un <dispositivo>.feats por modelo: AndroidHigh, AndroidLow, iPhone8,2…; RC4 + XML)
```

Con `adb`:

```
adb pull /sdcard/Android/data/com.ea.games.r3_row/files/.depot/Shaders data/depot/Shaders
adb pull /sdcard/Android/data/com.ea.games.r3_row/files/.depot/feats   data/depot/feats
```

No hace falta nada más del teléfono (ni la biblioteca `.so`, ni el APK).

### Ejecutar la verificación con datos reales

```
rr3_real_shaders data/depot AndroidHigh        # también AndroidLow, iPhone8,2, ...
```

Descifra y carga la tabla de *features* del dispositivo y todos los pares de shaders. Resultado esperado con `AndroidHigh`:

```
features: id(FOG)=0 id(MOTION_BLUR_CAMERA_WRITE_ALPHA)=189 soportadas=171 ...
shaders=25 pares=40 errores=0 avisos=0 mensajes=0
```

Si la reconstrucción de los formatos fuese incorrecta aparecerían errores o avisos.

## Qué falta por reconstruir

Constructor y variaciones de `ShaderGL`, `ClearAllShaderVariations` y el final de `reloadShaderFeatures` en `ShaderManager`,
`CreateAttachments` y el constructor de `FramebufferGL`, `mtVertexBufferGL` y `mtIndexBufferGL`, la carga de texturas PVR/DDS (`LoadFromData`) y el registro de objetos
volátiles. Cada cabecera lista, al principio, lo que reconstruye y lo que no.

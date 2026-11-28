# Kitsu Desktop Assistant – Guía de Assets y Prompts de Modificación

Esta carpeta (`assets/states/`) almacena las imágenes PNG con transparencia del personaje interactivo.

> [!IMPORTANT]
> **Regla de estilo visual obligatoria para todas las imágenes:**
> Fondo 100% transparente (canal Alpha), borde blanco grueso tipo recorte de pegatina brusco (*sharp die-cut white outline sticker*), formato PNG.

---

## Consola de Modificación de Estados (Prompts Base)

Usa la imagen base original de tu personaje como referencia (`avatar.png` o tu diseño de base) e introduce estos comandos en tu generador de imágenes o asistente de edición (ChatGPT / Midjourney Image-to-Image / ControlNet / Stable Diffusion / Gemini):

### 1. Estado: Música (`1_music.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté escuchando música con audífonos grandes puestos sobre la cabeza, disfrutando del ritmo con los ojos abiertos y expresión alegre. Mantén el diseño exacto del personaje, agrega un borde blanco grueso tipo recorte de pegatina brusco y fondo 100% transparente." --out 1_music.png
```
- **1.1 Parpadeando (`1_1_music_blink.png`):**
```bash
kitsu-gen --image-ref ./1_music.png --prompt "Modifica este personaje con audífonos para que esté parpadeando con ambos ojos cerrados de forma natural y pacífica, misma postura exacta, borde blanco grueso tipo pegatina y fondo transparente." --out 1_1_music_blink.png
```
- **1.2 Hablando (`1_2_music_talking.png`):**
```bash
kitsu-gen --image-ref ./1_music.png --prompt "Modifica este personaje con audífonos para que parezca que está hablando o cantando, con la boca abierta modulando palabras de forma expresiva, misma ropa y postura, borde blanco tipo recorte y fondo transparente." --out 1_2_music_talking.png
```

---

### 2. Estado: Video (`2_video.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté sentado frente a una pequeña laptop viéndola atentamente, como si estuviera viendo una película o serie de video, con postura relajada y cómoda. Borde blanco grueso tipo recorte de pegatina y fondo transparente." --out 2_video.png
```
- **2.1 Parpadeando (`2_1_video_blink.png`):**
```bash
kitsu-gen --image-ref ./2_video.png --prompt "Modifica este personaje frente a la laptop para que esté parpadeando con los ojos cerrados suavemente mientras mira la pantalla, misma posición exacta, borde blanco sólido y fondo transparente." --out 2_1_video_blink.png
```
- **2.2 Hablando (`2_2_video_talking.png`):**
```bash
kitsu-gen --image-ref ./2_video.png --prompt "Modifica este personaje frente a la laptop para que parezca que está hablando o comentando lo que ve en la pantalla, con la boca abierta sonriendo, borde blanco grueso y fondo transparente." --out 2_2_video_talking.png
```

---

### 3. Estado: Estático / Disociando (`4_static.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté en estado completamente estático, distraída o disociando tiernamente con la mirada perdida en el vacío y mente en blanco en un solo frame quieto. Borde blanco grueso tipo recorte de pegatina y fondo transparente." --out 4_static.png
```
- **3.1 Parpadeo contemplativo (`4_1_static_blink.png`):**
```bash
kitsu-gen --image-ref ./4_static.png --prompt "Modifica este personaje disociando para que esté parpadeando despacio con los ojos cerrados de forma despreocupada y tranquila, misma pose exacta, borde blanco grueso y fondo transparente." --out 4_1_static_blink.png
```

---

### 4. Estado: Collab / Actividades Variadas (`5_*`)
- **4.1 Atento a la laptop (`5_1_collab_laptop.png`):**
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté atento y concentrado mirando fijamente la pantalla de una laptop abierta frente a él, postura de trabajo o colaboración seria y dedicada. Borde blanco tipo recorte y fondo transparente." --out 5_1_collab_laptop.png
```
- **4.2 Usando un teléfono (`5_2_collab_phone.png`):**
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté sosteniendo un teléfono móvil con ambas manos, mirando la pantalla del celular como si estuviera chateando o revisando redes sociales. Borde blanco grueso tipo recorte de pegatina y fondo transparente." --out 5_2_collab_phone.png
```
- **4.3 Leyendo un libro (`5_3_collab_book.png`):**
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté sentado leyendo un libro abierto con calma y concentración, sosteniendo las páginas con sus manos. Borde blanco grueso tipo pegatina y fondo transparente." --out 5_3_collab_book.png
```

---

### 5. Estado: Escuchando Música y Programando (`6_music_coding.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté concentrado trabajando en una laptop y al mismo tiempo tenga audífonos grandes puestos en las orejas, con dedos en el teclado escribiendo código y disfrutando el ritmo. Borde blanco grueso tipo recorte y fondo transparente." --out 6_music_coding.png
```
- **5.1 Parpadeando (`6_1_music_coding_blink.png`):**
```bash
kitsu-gen --image-ref ./6_music_coding.png --prompt "Modifica este personaje con audífonos y laptop para que esté parpadeando con los ojos cerrados en plena concentración, misma postura, borde blanco grueso y fondo transparente." --out 6_1_music_coding_blink.png
```
- **5.2 Hablando (`6_2_music_coding_talking.png`):**
```bash
kitsu-gen --image-ref ./6_music_coding.png --prompt "Modifica este personaje con audífonos y laptop para que parezca que está hablando o explicando una línea de código mientras escucha música, con la boca abierta, borde blanco tipo recorte y fondo transparente." --out 6_2_music_coding_talking.png
```

---

### 6. Estado: Solo Programando (`7_coding.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté únicamente programando, concentrado intensamente tecleando en su laptop, sin audífonos, expresión de enfoque informático. Borde blanco grueso tipo recorte de pegatina y fondo transparente." --out 7_coding.png
```
- **6.1 Parpadeando (`7_1_coding_blink.png`):**
```bash
kitsu-gen --image-ref ./7_coding.png --prompt "Modifica este personaje programando en la laptop para que esté parpadeando con los ojos cerrados momentáneamente, misma posición, borde blanco grueso y fondo transparente." --out 7_1_coding_blink.png
```
- **6.2 Hablando (`7_2_coding_talking.png`):**
```bash
kitsu-gen --image-ref ./7_coding.png --prompt "Modifica este personaje programando en la laptop para que parezca que está hablando o respondiendo en voz alta mientras sigue con las manos cerca del teclado, boca abierta, borde blanco y fondo transparente." --out 7_2_coding_talking.png
```

---

## Estados Especiales de Física

> **Activación en ambos motores (`bin/kitsu-widget` y `lib/widget.lua`):** Al **tocar** o **mantener presionado** el botón izquierdo del ratón sobre Kitsu, entra de inmediato al estado `dragged` (se alza y balancea). Al soltar, cae por gravedad (`falling`) y camina de regreso a su esquina (`walking`).
>
> **Orden de carga:** `KITSU_STATES_DIR` -> `KITSU_ASSISTANT_DIR` -> `assets/states/` -> `~/.config/kitsu/states/`.
> **Metadatos (`anim.json`):** Permite ajustar `fps`, `idle_static_ms`, `music_ms`, `video_ms`, `coding_ms`, `music_coding_ms`, `collab_laptop_ms`, `collab_phone_ms`, `collab_book_ms`, `dragged_ms`, `falling_ms`, `walking_ms` y `max_height`.

### 7. Siendo Arrastrada (`dragged.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté en estado de ser levantada y arrastrada por el cuello o la ropa trasera como un gatito suspendido en el aire, con extremidades colgando cómicamente y expresión sorprendida o desconcertada. Borde blanco grueso tipo pegatina y fondo transparente." --out dragged.png
```

### 8. Caída Libre (`falling.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que parezca que está cayendo en caída libre por gravedad en el aire, con los brazos y piernas agitándose cómicamente, el cabello y ropa flotando hacia arriba y cara graciosa de pánico o sorpresa. Borde blanco tipo pegatina y fondo transparente." --out falling.png
```

### 9. Caminando (`walking.png` o `walking_0.png` ... `walking_3.png`)
```bash
kitsu-gen --image-ref ./avatar.png --prompt "Modifica este personaje para que esté en pose de caminata lateral dando un paso, caminando hacia un lado con pasitos tiernos y decididos para volver a su esquina. Borde blanco grueso tipo recorte y fondo transparente." --out walking.png
```

---

## Tabla de Archivos y Correspondencia

| Archivo | Estado del Motor | Condición de Activación |
| :--- | :--- | :--- |
| `1_music.png` | `music` | Reproduciendo música en YouTube Music / Spotify |
| `1_1_music_blink.png` | `music_blink` | Parpadeo automático cada ~3.6 segundos con música |
| `1_2_music_talking.png` | `music_talking` | Cuando el modelo IA habla o muestra burbuja con música |
| `2_video.png` | `video` | Reproductor de video o streaming activo (`mpv`, `vlc`, YouTube, Netflix, etc.) |
| `2_1_video_blink.png` | `video_blink` | Parpadeo automático viendo video |
| `2_2_video_talking.png` | `video_talking` | IA hablando mientras hay video |
| `4_static.png` | `idle` / `idle_static` | En reposo / sin actividad |
| `4_1_static_blink.png` | `idle_static_blink` | Parpadeo natural disociando |
| `5_1_collab_laptop.png` | `collab_laptop` | Rotación de descanso ocioso (laptop) o Google Colab |
| `5_2_collab_phone.png` | `collab_phone` | Rotación de descanso ocioso (celular) |
| `5_3_collab_book.png` | `collab_book` | Rotación de descanso ocioso (libro) |
| `6_music_coding.png` | `music_coding` | Música reproduciéndose + editor abierto (`code`, `nvim`, etc.) |
| `6_1_music_coding_blink.png` | `music_coding_blink` | Parpadeo al escuchar música y programar |
| `6_2_music_coding_talking.png` | `music_coding_talking` | IA hablando mientras escucha música y programa |
| `7_coding.png` | `coding` | Editor de código activo sin música |
| `7_1_coding_blink.png` | `coding_blink` | Parpadeo al programar |
| `7_2_coding_talking.png` | `coding_talking` | IA hablando al programar |
| `dragged.png` | `dragged` | Al tocar, mantener presionado o arrastrar con clic izquierdo |
| `falling.png` | `falling` | Al soltar el clic y caer por gravedad |
| `walking.png` | `walking` | Caminata automática hacia la esquina inferior |

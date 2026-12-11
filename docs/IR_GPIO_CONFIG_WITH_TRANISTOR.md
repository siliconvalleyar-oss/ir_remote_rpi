# Configuración GPIO del LED IR CON transistor BC547

Documentación de cómo conectar un transistor BC547 para aumentar el alcance
del LED IR en el emulador IR-LG-Remote.

## Configuración con transistor

```
+3.3V ──── LED IR (ánodo) ── Cátodo ── Colector BC547
                       │
                       │ 1 kΩ
                       │
               Base BC547 ── GPIO4
                       │
                       │ 2.2 kΩ
                       │
                      GND
```

### ¿Cómo funciona?

| Estado GPIO4 | Transistor BC547 | LED IR | Comentario |
|-------------|----------------|--------|------------|
| **HIGH (3.3V)** | Saturado (encendido) | **ENCENDIDO** | El transistor conduce, corriente fluye por el LED |
| **LOW (0V)** | Apagado | **APAGADO** | Sin corriente en la base, transistor cortado |

### Archivo de configuración

El comportamiento está definido en:

**`src/drivers/IR_Transmitter.cpp`** (línea 45):

```cpp
// Inicializa con el LED apagado (nivel bajo).
bcm2835_gpio_write(gpioPin_, LOW);
```

**Nota importante**: Con esta configuración transistorada, inicializar a LOW apagará el LED.
Si se desea que el LED esté **encendido al iniciar**, cambiar a `HIGH`:

```cpp
bcm2835_gpio_write(gpioPin_, HIGH);
```

### Conexión física

```
+3.3V ──── LED IR (ánodo) ── Cátodo ── Colector BC547
                       │
                       │ 1 kΩ
                       │
               Base BC547 ── GPIO4
                       │
                       │ 2.2 kΩ
                       │
                      GND interno RPi
```

### Comparación de configuraciones

| Parámetro | SIN transistor | CON transistor BC547 |
|-----------|----------------|--------------------|
| **Alcance** | 2-3 metros | 5-8 metros |
| **GPIO4** | Controla directo | Controla por base |
| **Resistencia Base** | N/A (directo) | 2.2 kΩ |
| **Resistencia LED/Colector** | 470 Ω | 1 kΩ |
| **Complejidad** | Muy simple | Simple (3 componentes) |

### Advertencias

⚠️ **No exceder 3.3V** en GPIO4. El Raspberry Pi GPIO no tolera 5V.
⚠️ Verificar polaridad del LED IR (ánodo a +3.3V, cátodo a colector).
⚠️ La base-emitter voltaje del BC547 es ~0.7V, considera esto en el cálculo de corrientes.
⚠️ No conectar +5V al GPIO4 ni al LED (daño asegurado).

### ¿Para qué sirve?

Esta configuración es útil para:
- Aumentar el alcance del IR (de 2-3 a 5-8 metros)
- Proyectos donde se necesita mejor fiabilidad
- Desarrollo cuando se dispone de un transistor BC547

### Relación con `config/hardware.cfg`

Actualmente tiene:

```
IR_TX_GPIO=4
```

El GPIO mantiene el número 4. Los cambios son solo en la **electrónica externa** (añadiendo el transistor y resistencias).

### ¿Cómo afecta al código?

El código `IR_Transmitter.cpp` inicializa el GPIO en estado LOW. Con esta configuración transistorada:

- **Al iniciar**: LED estará **APAGADO** (porque GPIO es LOW)
- **Durante transmisión**: El código togglea el GPIO a 38 kHz, por lo tanto el LED parpadeará para enviar el código NEC
- **Para encender LED permanentemente** al iniciar: cambiar `LOW` por `HIGH` en la línea 45 de `IR_Transmitter.cpp`

### ¿Cómo volver a la configuración SIN transistor?

1. Eliminar el transistor y resistencias
2. Conectar: +3.3V -> LED Anodo -> LED Cátodo -> 470Ω -> GPIO4
3. El código funcionará como antes (GPIO LOW = LED ON)

### Cambiar a GPIO 22 (configuración original)

```
IR_TX_GPIO=22
```
Y reconectar el circuito anterior al pin físico 15 del conector de 40 pines.

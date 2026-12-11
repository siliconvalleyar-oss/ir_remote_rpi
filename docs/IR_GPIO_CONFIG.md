# Configuración GPIO del LED IR (SIN transistor)

Documentación de cómo funciona el LED IR cuando se conecta directamente al GPIO
de la Raspberry Pi sin usar transistor de potencia.

## Configuración actual (SIN transistor)

```
+3.3V ──── Anodo (+) LED IR ──── Cátodo (-) LED IR ──── 470Ω ── GPIO4
```

### ¿Cómo funciona?

| Estado GPIO4 | LED IR | Corriente |
|-------------|--------|-----------|
| **LOW (0V)** | **ENCENDIDO** | ~4.3 mA (límite GPIO) |
| **HIGH (3.3V)** | **APAGADO** | Sin corriente |

### Archivo de configuración

El comportamiento está definido en:

**`src/drivers/IR_Transmitter.cpp`** (línea 45):

```cpp
// Inicializa con el LED apagado (nivel bajo).
bcm2835_gpio_write(gpioPin_, LOW);
```

Y durante la transmisión NEC, el GPIO togglea entre LOW y HIGH a 38 kHz para
generar la señal de modulación.

### Conexión física

```
+3.3V ──── Anodo (+) LED IR
           │
           Cátodo (-) LED IR
                   │
                   470Ω
                     │
                   GPIO4
                     │
                   GND interno RPi
```

### Limitaciones

- **Alcance**: 2-3 metros máximo (misma habitación)
- **Corriente**: ~4.3 mA (máximo 16 mA del GPIO)
- **Sin transistor**: Sin amplificación de potencia
- **Señal**: 38 kHz modulación NEC integrada en el código

### Advertencias

⚠️ **No exceder 3.3V** en GPIO4. El Raspberry Pi GPIO no tolera 5V.
⚠️ **Resistencia 470Ω** recomendada para limitar corriente a ~4.3 mA.
⚠️ **Sin transistor**: El alcance será limitado comparado con configuración
  con transistor NPN (5-8 metros aproximados).
⚠️ **No conectar +5V** al LED o GPIO4 (daño asegurado).

### ¿Para qué sirve?

Esta configuración es útil para:
- Pruebas y desarrollo rápido
- Alcance corto (misma habitación)
- Proyectos donde no se quiere añadir componentes externos
- Aprendizaje de la tecnología IR

### Si necesita MAYOR alcance

Añada un transistor NPN (2N2222, BC547, S8050...) con la configuración:

```
GPIO4 ── R_base 1kΩ ── Base NPN
           │
Colector ── LED IR ── Cátodo
           │
Emitente ── GND
```

Con transistor, el código funciona Igual (GPIO4 = LOW enciende LED),
pero el transistor amplifica la corriente permitiendo mayor alcance.

### Cambiar a configuración CON transistor

1. Añadir transistor NPN a circuito
2. Añadir resistencia 1kΩ en base
3. El código **no requiere modificaciones** - funciona en ambas configuraciones
4. El GPIO4 sigue controlando en LOW = LED ENCAdo

### Relación con `config/hardware.cfg`

Actualmente tiene:

```
IR_TX_GPIO=4
```

Para volver a GPIO 22 (configuración original):

```
IR_TX_GPIO=22
```

Y reconectar el LED al pin físico 15 del conector de 40 pines.

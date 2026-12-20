"""ESPHome external component: a real Marstek CT (CT002, CT003) as grid meter.

The ESPHome counterpart of `src/astrameter/powermeter/marstek_meter.py`: polls
the CT over its own UDP protocol the way a battery does and publishes the
measured phase powers as sensors that `ct002`'s `power_sensor_l1..l3` can read.
Configured as a sensor platform, next to the `ct002:` block it feeds:

    sensor:
      - platform: marstek_meter
        ip: 192.168.1.50
        power_l1:
          id: grid_l1
        power_l2:
          id: grid_l2
        power_l3:
          id: grid_l3

It needs `ct002:` on the same device: it reuses that component's protocol code
and refuses to read the CT that component emulates.
"""

CODEOWNERS = ["@tomquist"]

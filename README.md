# smartLauHome

C++ hub for one house: device state, automations, and a backoffice.

Build and run:

```
make test
make run
```

The desk is at http://127.0.0.1:8091/

A device checks in with:

```
curl -s -X POST http://127.0.0.1:8091/api/apply \
  -H 'Content-Type: application/json' \
  -d '{"deviceId":"hall-motion","key":"motion","value":"true"}'
```

House state is stored in `data/house.json`. If that file is missing, the hub starts with a living room, kitchen, hall sensor, front door, and thermostat.

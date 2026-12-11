## Summary

<!-- What does this change and why? -->

## Changes

<!-- Bullet the important files or behaviours. -->

-

## Testing

<!-- Commands you ran and what you saw. -->

```bash
python3 -m unittest discover -s tests -v
cd firmware && pio run
```

- [ ] Python tests pass
- [ ] All four firmware targets build
- [ ] Simulator starts and the dashboard renders (`make demo`)
- [ ] Docs updated if behaviour, protocol, or wiring changed

## Checklist

- [ ] No credentials, Wi-Fi passwords, or `secrets.h` committed
- [ ] No cameras, microphones, or identity tracking added
- [ ] The 2005 trigger-log format is unchanged (or the change is documented)
- [ ] The frame version was bumped if the 22-byte layout changed

## Related issues

<!-- Fixes #... -->

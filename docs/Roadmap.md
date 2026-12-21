# Roadmap

## Next bench session

- Repair the disconnected external switch lead with the assembly fully unpowered. Identify the exact controller and adapter revision and investigate the intermittent USB removal separately.
- Check the last display receipt against the retained screen before any new action. Confirm reading, return and the battery icon on the repaired assembly. Record actual LOW and visual completion separately.
- Validate the candidate P3 light sleep at a settled view. Measure full-board sleep current, timer wake behavior, wake-key consumption, retained state and GPIO46. The expander interrupt is unconnected. Deep sleep is a separate design task.
- Characterize the voltage divider against independent readings. Document the battery pack, charger, polarity and protection only with matching hardware evidence.

## Software and reproduction

- Integrate compressed page caching behind a compatibility check with raw-cache and redraw fallback. Exercise partial writes, cancellation and invalid files before timing another turn.
- Publish a longer, fixed-workload series with temperature, trigger, visual grading, cache hit/miss and power measurements. Test a second independently assembled board.
- Extend public fixtures for chapter edge cases, duplicated numbers, interrupted progress writes and USB resumption. Add a reproducible automated firmware build.
- Evaluate bookmarks, font-size selection, EPUB, Wi-Fi transfer and enclosure work separately. Touch and front lighting are outside this first design. No release date is promised.

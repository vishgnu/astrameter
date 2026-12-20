# To do

Open items for this fork (`vishgnu/astrameter`). Tick them off as they are done.

## Contribute upstream (tomquist/astrameter)

Three changes are ready in substance: the Windows restart fix, the discharge
cutoff and the ESP32 CT reader (`marstek_meter`). Before offering them:

- [x] **CI: run the reader's C++ unit tests.** Add a step to the
      `ct002-host-protocol` job in `.github/workflows/ci.yml`:
      `uv run pytest tests/components/marstek_meter/test_marstek_meter_gtests.py -v`.
      Without it they skip everywhere, since the `validate` job has no cmake.
- [x] **CI: run the reader's ESPHome schema tests.** Add
      `tests/components/marstek_meter/test_marstek_meter_codegen.py` to the
      codegen step of the `ct002-host-e2e` job, which lists its files by name.
- [x] **Changelog:** trim the discharge-cutoff bullet under `## Next` to about
      30 words (`AGENTS.md` asks for that).
- [ ] **One branch per change, based on `upstream/develop`** (not on this
      fork's `main`, which also holds the v2.5.0 release merges and
      `boards/`):
  - [ ] Windows restart fix: `7c0607a`
  - [ ] Discharge cutoff: `6abf56f` + `3e1436c`
  - [ ] CT reader: `c102a90` + the two CI fixes above
- [ ] Keep `boards/guition-jc3248w535/` and this file on the fork only: they are
      personal setup, not part of the project.
- [ ] Optional: run the dashboard's Playwright tests (`cd web && npm run e2e`),
      since the cutoff adds two fields to the guided form. CI runs them anyway.
- [ ] Decide whether to wait for the real CT before offering the reader: it has
      only run against a simulated CT so far. Say so in the PR either way.
- [ ] When opening each PR: base `develop` (GitHub suggests `main`), fill in
      the template's "Why" and checklist, then add the PR number to that
      change's changelog bullet. Status updates go in the PR description, not
      as top-level comments.

## When the CT002 arrives

- [ ] Install the clamps on L1/L2/L3, arrows as the CT's manual says.
- [ ] Add the CT in the Marstek app so it joins the **same Wi-Fi as the battery
      and the board**. Give it a fixed IP in the FRITZ!Box.
- [ ] **Do not** select the real CT as the battery's meter: the battery stays on
      the board's CT (`MST-TPM_…`); the board reads the real CT.
- [ ] Follow the `REAL CT` notes in
      `boards/guition-jc3248w535/astrameter-display.yaml`: `ct_ip`, the
      `marstek_meter` sensor in place of the two test sensors,
      `power_sensor_l2` / `l3` on `ct002:`, `test_mode: false`. Then flash.
      (This switched-over variant has been compiled once already.)
- [ ] Check: the status bar shows "Meter" green and the log says
      `Found … CT … at <ip>`.
- [ ] Check the clamp direction: a kettle on should push the grid number up
      (amber, IMPORTING).
- [ ] Check the battery leaves phase "detecting" (A/B/C) and the grid settles
      near 0 W (teal, BALANCED).
- [ ] Watch what the water heater really draws and adjust `discharge_cutoff`
      (now 2500 W) if needed.

## Decisions pending

- [ ] Test mode "test value = house consumption" (grid = house − battery), so
      the battery can finish phase detection before the CT is in. At 0 W it
      stays idle; above 0 W the battery really discharges.

## Housekeeping

- [ ] Change the Marstek account password (it appeared in a chat session).
- [ ] Delete the old "AstraMeter CT002" (`02b250c8c759`) from the PC tests in
      the Marstek app.
- [ ] Give the battery and the board fixed IPs in the FRITZ!Box, and find the
      network the battery keeps switching to.
- [ ] Back up `secrets.yaml` from `C:\01_Projects\astrameter-esp` (not in git
      on purpose).

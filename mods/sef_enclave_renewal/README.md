# Enclave Auto-Renewal

Copy both `sef_enclave_renewal.mod` and the `sef_enclave_renewal` folder into
`Documents/Paradox Interactive/Stellaris/mod`. Enable **Enclave Auto-Renewal**
in the launcher playset. This is a standalone gameplay mod for Stellaris 4.6
with Leviathans. All multiplayer participants should enable it together.

Enabling the mod authorizes spending Energy Credits at the current price
whenever a human player's deal expires. Make the first purchase yourself.
Renewals of Curator Insight, Artisan patronage and all five quantities from
each of the three strategic resource traders skip the sales confirmation.
To mute the cost notification, turn off **Enclave Deal Renewed** under
Diplomacy in Message Settings. To resume manual renewals, disable the mod
before loading the save. Future renewals use vanilla event IDs.

The trader's scheduled event identifies the enclave alone. A monthly check
remembers the tier for 45 days, including on existing saves. If the first
renewal comes before that check, choose the tier manually. Insufficient
funds or reserves also leave the decision to you. The mod does not initiate
purchases, hire mercenaries or automate other enclave services.

## Compatibility and checks

The early event file takes precedence over vanilla `leviathans.150–152`,
`.315` and `.509`. Expect five duplicate event entries against
`leviathans_events_1.txt` in error.log. Other overrides of those IDs conflict.
The late file inherits the manual dialogs from vanilla after their bases load.

For a gameplay check, buy all five services, let a monthly pulse pass and
save before expiration. Check the energy debit, quantities, patron events
and next renewal dates. Reload with insufficient energy and check that
the dialogs allow declining without a charge. Repeat with the mod disabled
to check the original scheduled events.

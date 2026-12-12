# AmuSlate invite-only beta

## Release status

The free staging firmware and hosted pairing site passed the bench checks below. The beta invitation remains a draft. The first invited users still need to try the full flow themselves using separately provisioned staging accounts.

| Check | Evidence and status |
| --- | --- |
| Installed console | December 12 regular firmware boots, sees microSD and touch, reconnects to its saved Wi-Fi, and loads local save revision 48. |
| Hosted crossplay | The physical console and Chrome completed a draw on free staging. Four automatic-reply exchanges took 7.02–8.82 seconds. The test used a provisioned clock and test session on the console. |
| Storage and recovery | The earlier physical staging test verified seven to eight to seven active slots and a readable completed save after reboot. The current native regressions exercise checkpoint capacity, immutable retries, and interrupted transactions. |
| Candidate-specific recovery | Passed on the instrumented staging build. The queued move had one server receipt after reconnect. A fresh browser-assisted sign-in after reboot loaded the exact completed board from the primary save. |
| Website onboarding | The staging player page uses a provisioned test email and password. An internal Chrome account has completed the online flow. Verify login and match access for each approved tester before sending invitations. |
| Console onboarding | Browser-assisted staging sign-in passed after a reboot. The console bootstraps its clock from a signed Wi-Fi response and shows a pairing code for the hosted website. |

[Free staging player](https://4d32f244.amuslate-preview.pages.dev/player#online-table) · [Latest timing run](../hardware-diagnostics/reports/live-crossplay-fast-open-20261212/turn-timings.md) · [Earlier physical checkpoint acceptance](../hardware-diagnostics/reports/hosted-crossplay-20261211/serial.log)

Battery and haptics remain deferred until final assembly. The first cohort is a small invited group, with account setup confined to staging.

## Tester invitation draft

We're testing online Tic-Tac-Toe between the AmuSlate console and a web browser. Use the staging sign-in we provide, open Online Tic-Tac-Toe, and select **Find opponent** when your test partner is ready.

Play one full game. Then reopen the browser page or sign in again on the console and check that the same result is there. If a move is slow, record which device made it, when the mark appeared on that device, and when it appeared on the other device. If a tap seems missed, note the square and whether the screen was refreshing. Include the console firmware version and browser name in your report. Please omit passwords and sign-in codes.

## Staging firmware candidate

The December 12 staging image compiled successfully, points at the free staging backend, and includes matchmaking. The replay-only player token and move commands are absent. SHA-256: $h

## Standalone clock update

The signed-clock staging candidate rebooted and reported CLOCK_AUTO ready=1 after reconnecting to saved Wi-Fi. The build omits both USB clock provisioning and injected player sessions. The console verifies a signed random challenge before setting its clock and uses the regular certificate-checked connection for sign-in. The signed response was independently verified against the staging public key. Host cases rejected replay, truncation, timestamp changes and signature changes.

The next blocker is email delivery. Staging sends a magic link under the default template and the dashboard requires custom SMTP to change it to a numeric code. The console expects a numeric code, so no sign-in email was sent. The physical Wi-Fi drop and completed-save reboot check with the normal player login is still pending. The staging candidate is installed for this test. Image SHA-256 $h.

## Browser-assisted staging sign-in

The hosted [console pairing preview](https://console-pairing.amuslate-preview.pages.dev/player#online-table) pairs a signed-in staging player with the code displayed by the console. A code expires after five minutes. The console redeems the approved session once over its certificate-checked transport. The staging storage keeps only the digest of the console secret and, once approved, an encrypted access token. Redemption removes the pending record. The console does not receive a password or refresh token.

On physical hardware, Chrome approved a console-generated code and the console verified the account. The test disconnected Wi-Fi after saving O at revision 3 and before its first send. Chrome received O after reconnect, and the staging database recorded one receipt for that move. The match completed as a draw at revision 10, board XXOOXXXOO. After another reboot, approval on the hosted pairing preview signed the console back in. Its normal save API loaded revision 10, acknowledgment 10, from the primary checkpoint.

The automated navigation and drop commands were present only in the test image. The firmware prepared for regular staging use shows the hosted pairing address on the console. This run used disposable accounts on the free staging backend.

[Wi-Fi interruption serial log](../hardware-diagnostics/reports/staging-browser-pairing-20261212/pairing-test.log) · [Hosted approval and post-reboot readback](../hardware-diagnostics/reports/staging-pairing-readback-20261212/hosted-readback.log)


# Account erasure draft

This review draft attaches an application cleanup hook to hard deletion in Supabase Auth. Only isolated PostgreSQL with test accounts is supported at this stage. A future self-service account flow must reauthenticate the requester and verify ownership through Supabase Auth before an authorized server uses its managed hard-delete operation. An ordinary application session cannot invoke the hook. Unlinking a provider or soft-deleting an Auth user does not run this hook.

## Match and receipt behavior

- Active authoritative matches use the existing departure transition. The account's seat becomes intermediate AI while a human remains. The last human's departure cancels the match and removes pending AI work without awarding a winner.
- Deletion closes pending matches that would lose their creator or a reserved seat. A legacy active match with a removed seat closes with its last stored board. Legacy terminal rows retain the integer turn field required by the existing schema.
- A completed authoritative match keeps its board, winner or draw, turn and version. Its removed human seat becomes an empty historical seat. An existing AI substitution keeps its policy and seat. A remaining user keeps their own history and receipts.
- A deleted account's action receipts, private state and chat messages cascade with the profile. Creation receipts belonging to other accounts keep their reserved action ID and acknowledgement but drop their invitation list if it included the deleted account. Retries of those creation requests fail with the existing payload-conflict error.
- Match creators and the private departure ledger keep an opaque account UUID for provenance and policy dispatch. The retired identity row contains that UUID and the retirement time. It has no profile, credentials, name or ability to restore membership. A former creator cannot cancel an active match, even with an old session or receipt.

## Device and Auth behavior

Deletion unpairs owned hardware, revokes enrollment and check-in credentials, clears consent and pending lost-device requests, deletes raw check-ins and cascades normalized location events and their queued alerts. Hardware inventory and non-location audit metadata remain. Location notifications already handed off to an external provider are outside the database transaction. The draft applies the existing Auth foreign key cascade to profile and application data. Hosted session and refresh-token removal, Storage ownership behavior, role privileges, alert delivery races and retained-ID policy still need hosted verification.

## Transaction boundaries

New match ownership, invitations, profile registration and device claims serialize with retirement. Cleanup takes admission policy locks in the same order as match creation and start, then locks affected matches by ID. The Auth parent lock serializes new profile registration. The application cleanup and Auth deletion commit together. A database failure rolls back the roster change, queue, device cleanup and account removal. The managed integration should submit individual account deletions.

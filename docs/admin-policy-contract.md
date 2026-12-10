# Scoped administration and policy audit draft

Group, membership, and game-restriction writes use authenticated RPCs. Direct table writes are revoked from application roles. A current administrator profile and a current operation-specific grant are both required. Re-promoting a demoted account requires fresh grants. Only the trusted database operator can manage grants in this draft. Existing administrator profiles receive scopes through explicit enrollment.

| Scope | Access |
| --- | --- |
| `groups.manage` | Create, edit, and remove groups. Add or remove members. Read group records and memberships. |
| `restrictions.manage` | Create or remove a restriction for one account or group. Edit the reason. Read restriction records and group names needed to choose targets. |
| `audit.read` | Read the private policy audit through bounded pages. |
| `devices.provision` | Issue setup keys for unowned consoles and list unpaired inventory. |
| `devices.recover` | Request or cancel recovery for a known owned console under the owner's consent. Stop tracking. |

Players can still read groups they belong to, their own memberships, and restrictions that apply to them. A restriction's reason is visible to affected players. A group with a game restriction cannot be deleted through the group command until an authorized operator removes the rule. Group removal cascades memberships. Existing game catalog operations are outside these three policy scopes.

Call `admin_create_group`, `admin_update_group`, `admin_delete_group`, and `admin_set_group_member` for groups. Call `admin_create_game_restriction`, `admin_update_game_restriction`, and `admin_delete_game_restriction` for restrictions. Create returns a UUID. Updates, deletes, and membership commands return whether they changed a row. Avoid blindly replaying a create after an uncertain HTTP result. Inspect the current scoped records first.

The audit records the actor UUID when a live account is available, the resource and operation, the changed field names, and identifiers needed to relate events. The audit omits free-text group names, descriptions, and restriction reasons. A system cascade can have a null actor. Successful changes and their audit rows commit together, including account-erasure cascades. No-ops do not make duplicate entries. The authenticated audit API does not permit updating or deleting audit records. Audit pages return decimal-string IDs. Pass the last ID as `p_before_id` to read older events.

The draft preserves match admission semantics. An applicable restriction blocks new creation, invitation acceptance, or authoritative start at its database lock boundary. Changes do not revoke a committed, already-started match. Hosted role verification, operator provisioning, administrative session policy and the separate admin portal remain release work.

Device provisioning and recovery scopes do not expose another account’s location history or authorize a transfer of ownership.

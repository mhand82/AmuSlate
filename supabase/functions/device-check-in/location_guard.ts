type Directives = {
  location_directive_id?: unknown;
  location_tracking_enabled?: unknown;
  is_lost?: unknown;
  request_location_next_wake?: unknown;
};

export async function resolveAuthorizedScan<Observation, Location>(
  observations: Observation[],
  scanCompleted: boolean,
  directiveId: string | null,
  readDirectives: () => Promise<Directives | null>,
  resolveLocation: (observations: Observation[]) => Promise<Location | null>,
): Promise<Location | null> {
  if (!scanCompleted || observations.length === 0 || !directiveId) return null;
  const directives = await readDirectives();
  if (directives?.location_directive_id !== directiveId || directives.location_tracking_enabled !== true ||
      (directives.is_lost !== true && directives.request_location_next_wake !== true)) return null;
  return resolveLocation(observations);
}

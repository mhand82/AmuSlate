// Never replay a request using a different sign-in's credentials. A request
// whose grant became stale before dispatch must be retried by the caller.
export function createSessionFetch({ getSession, renew, fetch: transport = globalThis.fetch.bind(globalThis) }) {
  const interrupted = () => new Response(null, { status: 503 });
  return async function fetchWithSession(url, options) {
    const original = getSession();
    const authorization = options.headers.Authorization;
    if (!original?.accessToken || authorization !== 'Bearer ' + original.accessToken) {
      return interrupted();
    }
    const response = await transport(url, options);
    if (original !== getSession()) return interrupted();
    if (response.status !== 401 || !original.refreshToken) return response;

    // A 401 is returned before the RPC executes. Concurrent reads and actions
    // can share a refresh; if the grant already rotated, reuse the new grant.
    if (authorization === 'Bearer ' + original.accessToken) {
      original.renewal ??= renew(original.refreshToken);
      let data;
      try {
        data = await original.renewal;
      } catch (error) {
        if (original !== getSession()) return interrupted();
        if ([400, 401, 403].includes(error.status)) return response;
        throw error;
      } finally {
        delete original.renewal;
      }
      if (original !== getSession()) return interrupted();
      if (data?.user?.id !== original.accountId || !data.access_token || !data.refresh_token) return response;
      original.accessToken = data.access_token;
      original.refreshToken = data.refresh_token;
    }
    const retried = await transport(url, {
      ...options,
      headers: { ...options.headers, Authorization: 'Bearer ' + original.accessToken },
      signal: AbortSignal.timeout(8000),
    });
    return original === getSession() ? retried : interrupted();
  };
}

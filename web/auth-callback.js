const page = (title, message) => `<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>${title}</title><style>body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#161616;color:#fafafa;display:grid;place-items:center;height:100vh;margin:0}main{text-align:center;max-width:420px;padding:24px}h1{font-size:24px;margin:0 0 10px}p{color:#aeaeae;line-height:1.5;margin:0}</style></head><body><main><h1>${title}</h1><p>${message}</p></main></body></html>`;

export default {
  async fetch(request) {
    const url = new URL(request.url);
    if (url.pathname !== "/callback") {
      return new Response(page("Blood Chat", "This page is the Blood Chat sign-in callback."), {
        status: 404,
        headers: { "content-type": "text/html; charset=utf-8", "cache-control": "no-store" },
      });
    }
    const state = url.searchParams.get("state") || "";
    const match = /^(\d{2,5})\./.exec(state);
    const port = match ? Number(match[1]) : 0;
    if (!Number.isInteger(port) || port < 1024 || port > 65535) {
      return new Response(page("Blood Chat sign-in", "Missing or invalid sign-in state. Return to Blood Chat and try again."), {
        status: 400,
        headers: { "content-type": "text/html; charset=utf-8", "cache-control": "no-store" },
      });
    }
    const target = new URL(`http://localhost:${port}/callback`);
    for (const [key, value] of url.searchParams) {
      target.searchParams.append(key, value);
    }
    return new Response(null, {
      status: 302,
      headers: { location: target.toString(), "cache-control": "no-store" },
    });
  },
};
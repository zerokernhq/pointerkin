// The same handler runs on Cloudflare Pages and Vercel. Only the counter
// uses GitHub's API and no visitor headers are copied into the request.
export default {
  async fetch(request, env) {
    if (new URL(request.url).pathname !== "/api/downloads") {
      return env?.ASSETS
        ? env.ASSETS.fetch(request)
        : new Response(null, { status: 404 });
    }
    if (request.method !== "GET")
      return new Response(null, { status: 405, headers: { Allow: "GET" } });

    try {
      const response = await fetch(
        "https://api.github.com/repos/zerokernhq/pointerkin/releases/latest",
        {
          headers: { "User-Agent": "Pointerkin" },
          signal: AbortSignal.timeout(4000),
          cf: { cacheEverything: true, cacheTtl: 300 },
        },
      );
      if (!response.ok) return new Response(null, { status: 503 });
      const release = await response.json();
      const counts = Object.fromEntries(
        release.assets
          .filter((asset) => asset.state === "uploaded")
          .map((asset) => [asset.name, asset.download_count]),
      );
      return Response.json(
        { tag: release.tag_name, counts },
        { headers: { "Cache-Control": "public, max-age=60, s-maxage=300" } },
      );
    } catch {
      return new Response(null, { status: 503 });
    }
  },
};

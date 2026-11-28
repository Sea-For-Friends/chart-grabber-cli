function getUrl(tile, ctx) {
  if (tile.lonRight < -36 || tile.lonLeft > 43 || tile.latTop < 15) {
    return "";
  }
  return template(ctx.urlBase);
}

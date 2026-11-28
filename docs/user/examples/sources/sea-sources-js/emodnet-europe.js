function getUrl(tile, ctx) {
  if (tile.lonRight < -70.5 || tile.lonLeft > 43 || tile.latTop < 11) {
    return "";
  }
  return template(ctx.urlBase);
}

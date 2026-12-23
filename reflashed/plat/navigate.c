// The page around the movie: getURL / navigateToURL, and Flash Player's allowScriptAccess / allowNetworking.
//
// AIR's CorePlayer keeps all of Flash Player's rules (CorePlayer::BrowserInteractionPermitted: "sameDomain"
// compares the movie's domain with the page's; FlashSecurity::URLRequestPermitted; the errors #2051, #2060,
// #2137, #2146), but AIR has no page: CorePlayer::GetAbsolutePageURL answers "none", nothing sets the two
// HTML parameters, and links are limited to a list of schemes per sandbox (none at all for the web: every
// navigateToURL threw #2193). 0 the page's address, 1 the top window's, 2 allowScriptAccess, 3
// allowNetworking, 4 allowFullScreen, 5 allowFullScreenInteractive, 6 "true", 7 scale, 8 salign, 9 bgcolor,
// 10 menu, 11 wmode as a projector; its length, 0: none
int host_page_param(int which, char *buf, int n);
int host_navigate(const char *url, const char *window, const char *post, int postLen, const char *headers);
void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(unsigned long n, int opts);
_Bool _ZN10CorePlayer23SetOutboundScriptAccessEPKc(void *cp, const char *s);
_Bool _ZN10CorePlayer18SetAllowNetworkingEPKc(void *cp, const char *s);
_Bool _ZN10CorePlayer18SetAllowFullScreenEPKc(void *cp, const char *s);
_Bool _ZN10CorePlayer29SetAllowFullScreenInteractiveEPKc(void *cp, const char *s);
int _ZNK10CorePlayer21CalcCorePlayerVersionEv(const void *cp);
char *_Z22CreateURLAsEscapedMBCSPKci(const char *url, int version);
void _ZN4MMgc12SystemDeleteEPv(void *p);  // CreateStr allocates with SystemNew

// CorePlayer::PageURL_t: 0 an address (the caller frees it), 1 none
static void page(int which, int *status, char **out) {
  static char b[8192];
  int n = host_page_param(which, b, sizeof b);
  *status = 1;
  *out = 0;
  if (n <= 0) {
    return;
  }
  char *p = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(n + 1, 0);
  for (int i = 0; i < n; i++) {
    p[i] = b[i];
  }
  p[n] = 0;
  *status = 0;
  *out = p;
}

void _ZN10CorePlayer18GetAbsolutePageURLEPNS_9PageURL_tEPPc(void *cp, int *status, char **out) {
  (void)cp;
  page(0, status, out);
}

void _ZN10CorePlayer19GetTopWindowPageURLEPNS_9PageURL_tEPPc(void *cp, int *status, char **out) {
  (void)cp;
  page(1, status, out);
}

// the HTML parameters, set before the movie runs (flashvars.c, asked for the root movie's FlashVars)
void air_page_look(void *cp);  // pageapi.c
int air_projector;  // Adobe's projector rather than its plug-in (tests)

void air_page_params(void *cp) {
  char b[32];
  // what needs a user's action works without one: CoreGlobals' switch that
  // CorePlayer::DoesExecutionResultFromUserAction looks at
  if (host_page_param(6, b, sizeof b) > 0) {
    air_projector = 1;
    (*(char **)((char *)cp + 32))[227] = 1;
  }
  if (host_page_param(2, b, sizeof b) > 0) {
    _ZN10CorePlayer23SetOutboundScriptAccessEPKc(cp, b);
  }
  if (host_page_param(3, b, sizeof b) > 0) {
    _ZN10CorePlayer18SetAllowNetworkingEPKc(cp, b);
  }
  // AIR allows both unless told otherwise
  _ZN10CorePlayer18SetAllowFullScreenEPKc(cp, host_page_param(4, b, sizeof b) > 0 ? b : "false");
  _ZN10CorePlayer29SetAllowFullScreenInteractiveEPKc(cp, host_page_param(5, b, sizeof b) > 0 ? b : "false");
  air_page_look(cp);
}

// Flash Player's version of this check allows everything (the other checks still run)
_Bool _ZN10CorePlayer28StrictValidateURLForNavigateEPKcN4MMgc5GCAPI5GCRefI15SecurityContextEEb(
    void *cp, const char *url, int ctx, _Bool b) {
  return 1;
}

// PlatformPlayerBase::DoNavigateToURLImpl. AIR for iOS escaped the whole address for SWFs before version 15,
// "%" included
// (%2D arrived as %252D), and dropped the target window, POST data and headers. Flash Player escapes only
// what is not ASCII. $W/layout: 32, 36, 40, 44, 48
struct URLRequest {
  char pad[32];
  char *url, *window, *post;
  int postLen;
  char *headers;
};

// CorePlayer::GetURL drops fscommands (irpatch.txt asks here instead): not NULL when it was one
// (fullscreen.c)
int air_fscommand(void *cp, const char *url, const char *args);

const char *air_fscommand_url(const char *url, void *cp, struct URLRequest *r) {
  return url && air_fscommand(cp, url, r->window) ? url : 0;
}

_Bool _ZN8CTPlayer19DoNavigateToURLImplEP10URLRequest(void *cp, struct URLRequest *r) {
  if (!r || !r->url) {
    return 0;
  }
  char *u = _Z22CreateURLAsEscapedMBCSPKci(r->url, _ZNK10CorePlayer21CalcCorePlayerVersionEv(cp));
  if (!u) {
    return 0;
  }
  _Bool ok = host_navigate(u, r->window, r->post, r->post ? r->postLen : -1, r->headers);
  _ZN4MMgc12SystemDeleteEPv(u);
  return ok;
}

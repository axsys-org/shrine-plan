// Native iOS HTTP driver stub/bridge for Enki (replaces libcurl http.c on iOS).
extern "C" {
#include "actor_internal.h"
#include <stddef.h>

size_t er_http_inflight_count(const er_scheduler* sys) {
  return sys ? sys->http_inflight_n : 0;
}

void er_http_service(er_scheduler* sys, er_actor* a, uint32_t argc,
                     pl_val* args) {
  (void)sys;
  (void)argc;
  (void)args;
  er_crash_msg(a, "http-fetch-unimplemented-ios");
}

void er_http_pump(er_scheduler* sys) {
  (void)sys;
}

bool er_http_idle(er_scheduler* sys) {
  (void)sys;
  return false;
}

bool er_http_outstanding(const er_scheduler* sys) {
  return sys && (sys->http_inflight_n > 0 || sys->http_parked_n > 0);
}

bool er_http_mt_pump(er_scheduler* sys) {
  (void)sys;
  return false;
}

void er_http_teardown(er_scheduler* sys) {
  if (!sys) return;
  sys->curlm = NULL;
  sys->http_inflight = NULL;
  sys->http_inflight_n = 0;
  sys->http_done_head = NULL;
  sys->http_done_tail = NULL;
  sys->http_parked_n = 0;
  sys->http_pumping = false;
}

} // extern "C"

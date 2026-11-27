#ifndef GITAM_HTTP_SERVER_H
#define GITAM_HTTP_SERVER_H

/* Start blocking HTTP/1.1 JSON API + Web Explorer server on bind_addr:port. */
int http_server_run(const char *dataset_root, const char *bind_addr, int port);

#endif

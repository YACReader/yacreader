#ifndef COMICFILECONTROLLER_V3_H
#define COMICFILECONTROLLER_V3_H

#include "httprequest.h"
#include "httprequesthandler.h"
#include "httpresponse.h"
#include "library_ids.h"

// the original file of a comic of the library; a Range request continues a download that was interrupted
class ComicFileControllerV3 : public stefanfrings::HttpRequestHandler
{
    Q_OBJECT
    Q_DISABLE_COPY(ComicFileControllerV3)
public:
    ComicFileControllerV3(int libraryId, ComicId comicId);

    void service(stefanfrings::HttpRequest &request, stefanfrings::HttpResponse &response) override;

private:
    int libraryId;
    ComicId comicId;
};

#endif // COMICFILECONTROLLER_V3_H

#ifndef CHAT_LAYOUT_H
#define CHAT_LAYOUT_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef unsigned long long P2P_CLIENT_ID;

#pragma pack(push, 1)

struct P2P_CLIENT_INFO
{
    P2P_CLIENT_ID clientId;
    char account[64];
};

struct P2P_CHAT_MESSAGE
{
    P2P_CLIENT_ID senderId;
    char senderAccount[64];
    char text[4097];
};

#pragma pack(pop)

typedef void (__cdecl *CHAT_PFN_P2PSetNotifyWindow)(HWND);
typedef int  (__cdecl *CHAT_PFN_P2PRefreshClientList)(void);
typedef int  (__cdecl *CHAT_PFN_P2PGetClientCount)(void);
typedef int  (__cdecl *CHAT_PFN_P2PGetClientInfo)(
    int index,
    P2P_CLIENT_INFO* info);
typedef int  (__cdecl *CHAT_PFN_P2PSendMessage)(
    P2P_CLIENT_ID targetId,
    const char* text);
typedef int  (__cdecl *CHAT_PFN_P2PGetMessage)(
    P2P_CHAT_MESSAGE* msg);

struct CHAT_BUSINESS_API
{
    CHAT_PFN_P2PSetNotifyWindow    P2PSetNotifyWindow;
    CHAT_PFN_P2PRefreshClientList P2PRefreshClientList;
    CHAT_PFN_P2PGetClientCount    P2PGetClientCount;
    CHAT_PFN_P2PGetClientInfo     P2PGetClientInfo;
    CHAT_PFN_P2PSendMessage       P2PSendMessage;
    CHAT_PFN_P2PGetMessage        P2PGetMessage;
};

#ifndef WM_P2P_CLIENT_LIST
#define WM_P2P_CLIENT_LIST  (WM_APP + 500)
#endif

#ifndef WM_P2P_CHAT_MESSAGE
#define WM_P2P_CHAT_MESSAGE (WM_APP + 501)
#endif

BOOL ChatLayout_Initialize(HINSTANCE hInstance,const CHAT_BUSINESS_API* api);

void ChatLayout_Uninitialize(void);
HWND ChatLayout_OpenChat(HWND hOwner,P2P_CLIENT_ID targetId,const char* account);
void ChatLayout_OnClientListChanged(void);
void ChatLayout_OnMessageAvailable(void);
void ChatLayout_OnDisconnected(void);
void ChatLayout_SetBusinessApi(const CHAT_BUSINESS_API* api);

#endif
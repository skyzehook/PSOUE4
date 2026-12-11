#pragma once
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>
#include <cstdint>
#include <stdexcept>
#include <vector>
#include <fstream>
#include <iomanip>
#include <TlHelp32.h>
#include <filesystem>
#include <thread>
#include <atomic>
#include <mutex>
#include <memory>
#include <map>

namespace PsoProcesses {
class Manager {
    struct Child {
        HANDLE process=nullptr;
        DWORD pid=0;
        std::atomic<bool> failed{false};
        std::atomic<const char*> stage{"waiting_for_game_start"};
        DWORD win32Error=0;
        DWORD loaderResult=0;
        bool loaderResultKnown=false;
        bool diagnosticWritten=false;
        int port=0;
        void Fail(const char* step,DWORD error=0) {
            stage=step;
            win32Error=error;
            failed=true;
        }
        ~Child(){if(process)CloseHandle(process);}
    };
    HANDLE job=nullptr;
    std::filesystem::path game,dll,logs;
    std::map<std::string,std::shared_ptr<Child>> children;
    static DWORD CheckModule(DWORD pid,const std::wstring& name) {
        HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,pid);
        if(snap==INVALID_HANDLE_VALUE)return GetLastError();
        MODULEENTRY32W m{};m.dwSize=sizeof(m);
        DWORD result=ERROR_MOD_NOT_FOUND;
        if(Module32FirstW(snap,&m)){
            do {
                if(_wcsicmp(m.szModule,name.c_str())==0){result=ERROR_SUCCESS;break;}
            } while(Module32NextW(snap,&m));
            if(result!=ERROR_SUCCESS&&GetLastError()!=ERROR_NO_MORE_FILES)result=GetLastError();
        } else {
            result=GetLastError();
        }
        CloseHandle(snap);return result;
    }
    static void* RemoteLoadLibrary(DWORD pid) {
        const auto local=GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"LoadLibraryW");
        HMODULE owner=nullptr;
        if(!local||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(local),&owner))return nullptr;
        wchar_t path[MAX_PATH]{};if(!GetModuleFileNameW(owner,path,MAX_PATH))return nullptr;
        const auto name=std::filesystem::path(path).filename().wstring();
        const auto offset=reinterpret_cast<uintptr_t>(local)-reinterpret_cast<uintptr_t>(owner);
        HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,pid);
        if(snap==INVALID_HANDLE_VALUE)return nullptr;
        MODULEENTRY32W m{};m.dwSize=sizeof(m);void* target=nullptr;
        if(Module32FirstW(snap,&m))do{if(_wcsicmp(m.szModule,name.c_str())==0){target=reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(m.modBaseAddr)+offset);break;}}while(Module32NextW(snap,&m));
        CloseHandle(snap);return target;
    }
    static void Load(std::shared_ptr<Child> child,std::filesystem::path dllPath) {
        const auto startup=WaitForSingleObject(child->process,5000);
        if(startup!=WAIT_TIMEOUT){
            child->Fail("game_exited_before_dll_load",startup==WAIT_FAILED?GetLastError():0);
            return;
        }
        child->stage="resolve_loader";
        void* load=nullptr;
        for(int n=0;n<20&&!load;++n){load=RemoteLoadLibrary(child->pid);if(!load)Sleep(250);}
        if(!load){child->Fail("resolve_loader");return;}
        const auto full=dllPath.wstring();const auto bytes=(full.size()+1)*sizeof(wchar_t);
        child->stage="allocate_dll_path";
        auto* memory=VirtualAllocEx(child->process,nullptr,bytes,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!memory){child->Fail("allocate_dll_path",GetLastError());return;}
        SIZE_T written=0;
        child->stage="write_dll_path";
        const BOOL wrote=WriteProcessMemory(child->process,memory,full.c_str(),bytes,&written);
        if(!wrote||written!=bytes){
            const DWORD error=wrote?ERROR_PARTIAL_COPY:GetLastError();
            VirtualFreeEx(child->process,memory,0,MEM_RELEASE);child->Fail("write_dll_path",error);return;
        }
        child->stage="create_loader_thread";
        HANDLE thread=CreateRemoteThread(child->process,nullptr,0,reinterpret_cast<LPTHREAD_START_ROUTINE>(load),memory,0,nullptr);
        if(!thread){
            const DWORD error=GetLastError();
            VirtualFreeEx(child->process,memory,0,MEM_RELEASE);child->Fail("create_loader_thread",error);return;
        }
        child->stage="wait_for_dll_load";
        const auto waited=WaitForSingleObject(thread,20000);
        const DWORD waitError=waited==WAIT_FAILED?GetLastError():0;
        if(waited==WAIT_OBJECT_0) child->loaderResultKnown=GetExitCodeThread(thread,&child->loaderResult)!=FALSE;
        CloseHandle(thread);
        if(waited==WAIT_OBJECT_0)VirtualFreeEx(child->process,memory,0,MEM_RELEASE);
        if(waited!=WAIT_OBJECT_0){
            child->Fail(waited==WAIT_TIMEOUT?"dll_load_timeout":"wait_for_dll_load",waitError);
            return;
        }
        child->stage="verify_dll_module";
        const auto moduleName=dllPath.filename().wstring();
        const auto deadline=GetTickCount64()+2000;
        DWORD verification;
        do {
            verification=CheckModule(child->pid,moduleName);
            if(verification==ERROR_SUCCESS)break;
            const auto now=GetTickCount64();
            if(now>=deadline)break;
            const DWORD wait=WaitForSingleObject(child->process,static_cast<DWORD>((std::min)(deadline-now,100ULL)));
            if(wait==WAIT_OBJECT_0){child->Fail("game_exited_during_dll_verification",verification);return;}
            if(wait==WAIT_FAILED){child->Fail("wait_during_dll_verification",GetLastError());return;}
        } while(true);
        if(verification!=ERROR_SUCCESS){
            child->Fail(verification==ERROR_MOD_NOT_FOUND?"dll_module_not_detected":"dll_module_snapshot_failed",verification);
            return;
        }
        child->stage="dll_module_verified";
    }
public:
    Manager(std::filesystem::path gamePath,std::filesystem::path dllPath)
        :game(std::filesystem::absolute(gamePath)),dll(std::filesystem::absolute(dllPath)),logs(game.parent_path()/L"pso-dynamic-logs") {
        if(!std::filesystem::is_regular_file(game)||!std::filesystem::is_regular_file(dll))throw std::runtime_error("Game EXE or VDS DLL path is not a file");
        std::filesystem::create_directories(logs);
        job=CreateJobObjectW(nullptr,nullptr);if(!job)throw std::runtime_error("CreateJobObject failed");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){CloseHandle(job);job=nullptr;throw std::runtime_error("Job limit setup failed");}
    }
    ~Manager(){if(job)CloseHandle(job);}
    bool Start(const std::string& token,int port) {
        if(children.count(token))return false;
        SOCKET probe=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(probe==INVALID_SOCKET)return false;
        BOOL exclusive=TRUE;setsockopt(probe,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive));
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_ANY);addr.sin_port=htons(static_cast<u_short>(port));
        const bool free=bind(probe,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0;closesocket(probe);if(!free)return false;
        const std::wstring wide(token.begin(),token.end());
        std::wstring command=L"\""+game.wstring()+L"\" -nullrhi -nosound -nosplash -unattended -log -multihome=0.0.0.0 -pso-vds-host -port="+
            std::to_wstring(port)+L" -pso-gameport="+std::to_wstring(port)+L" -pso-job="+wide+
            L" -abslog=\""+(logs/(L"room-"+std::to_wstring(port)+L"-"+wide+L".log")).wstring()+L"\"";
        STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION process{};
        if(!CreateProcessW(game.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED,nullptr,game.parent_path().c_str(),&startup,&process))return false;
        if(!AssignProcessToJobObject(job,process.hProcess)){TerminateProcess(process.hProcess,1);CloseHandle(process.hThread);CloseHandle(process.hProcess);return false;}
        auto child=std::make_shared<Child>();child->process=process.hProcess;child->pid=process.dwProcessId;child->port=port;
        children[token]=child;ResumeThread(process.hThread);CloseHandle(process.hThread);
        std::thread(Load,child,dll).detach();
        return true;
    }
    bool Alive(const std::string& token) const {
        const auto it=children.find(token);return it!=children.end()&&!it->second->failed&&WaitForSingleObject(it->second->process,0)==WAIT_TIMEOUT;
    }
    bool Stop(const std::string& token) {
        auto it=children.find(token);if(it==children.end())return true;
        auto child=it->second;
        if(WaitForSingleObject(child->process,0)==WAIT_TIMEOUT){
            if(!TerminateProcess(child->process,0))return false;
            if(WaitForSingleObject(child->process,5000)!=WAIT_OBJECT_0)return false;
        }
        children.erase(it);return true;
    }
    std::vector<std::string> Dead() const {
        std::vector<std::string> out;
        for(const auto& [token,child]:children){
            if(Alive(token))continue;
            out.push_back(token);
            if(child->diagnosticWritten)continue;
            child->diagnosticWritten=true;
            const bool loaderFailed=child->failed.load();
            DWORD exitCode=0;
            const bool exitKnown=GetExitCodeProcess(child->process,&exitCode)!=FALSE;
            const auto terminated=WaitForSingleObject(child->process,0)==WAIT_OBJECT_0;
            const std::wstring wide(token.begin(),token.end());
            const auto path=logs/(L"room-"+std::to_wstring(child->port)+L"-"+wide+L".diagnostic.txt");
            SYSTEMTIME utc{};
            GetSystemTime(&utc);
            std::ofstream record(path);
            record<<"utc="<<std::setfill('0')<<utc.wYear<<'-'<<std::setw(2)<<utc.wMonth<<'-'<<std::setw(2)<<utc.wDay
                <<'T'<<std::setw(2)<<utc.wHour<<':'<<std::setw(2)<<utc.wMinute<<':'<<std::setw(2)<<utc.wSecond<<"Z\n"
                <<"port="<<child->port<<"\npid="<<child->pid
                <<"\nevent="<<(loaderFailed?"dll_loader_failed":"game_process_stopped")
                <<"\nloader_stage="<<child->stage.load()
                <<"\nprocess_terminated="<<terminated<<'\n';
            if(terminated&&exitKnown)record<<"process_exit_code=0x"<<std::hex<<exitCode<<std::dec<<'\n';
            if(loaderFailed){
                record<<"win32_error="<<child->win32Error<<'\n';
                if(child->loaderResultKnown)record<<"loader_thread_result=0x"<<std::hex<<child->loaderResult<<std::dec<<'\n';
            }
            record.close();
        }
        return out;
    }
};
}

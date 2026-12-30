#pragma once

#include <Windows.h>

namespace midisynth
{
    // Marks a live instance. The existence of the named mutex is the lock, not its ownership:
    // any thread can release it, and Windows removes it when the process is killed.
    class InstanceLock
    {
    public:
        InstanceLock() = default;
        InstanceLock(const InstanceLock&) = delete;
        InstanceLock& operator=(const InstanceLock&) = delete;
        ~InstanceLock() { Release(); }

        // False if another instance has it, including one run by another user.
        bool TryAcquire(const wchar_t* name)
        {
            if (m_handle != nullptr)
                return false;

            const HANDLE handle = CreateMutexW(nullptr, FALSE, name);
            if (handle == nullptr)
                return false;
            if (GetLastError() == ERROR_ALREADY_EXISTS)
            {
                CloseHandle(handle);
                return false;
            }
            m_handle = handle;
            return true;
        }

        void Release()
        {
            if (m_handle != nullptr)
                CloseHandle(m_handle);
            m_handle = nullptr;
        }

    private:
        HANDLE m_handle = nullptr;
    };
}

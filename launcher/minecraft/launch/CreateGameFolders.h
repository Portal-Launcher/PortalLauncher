/* Copyright 2013-2021 MultiMC Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <LoggedProcess.h>
#include <launch/LaunchStep.h>
#include <minecraft/auth/AuthSession.h>

#include <atomic>
#include <memory>

// Create the main .minecraft for the instance and any other necessary folders
class CreateGameFolders : public LaunchStep {
    Q_OBJECT
   public:
    explicit CreateGameFolders(LaunchTask* parent);
    virtual ~CreateGameFolders() {};

    virtual void executeTask();
    // Only while it waits for a restore, which goes on without the game. What was cut off is always finished.
    virtual bool canAbort() const;
    virtual bool abort();

   private:
    enum class Finishing { Waiting, Settling, Stopped };
    std::shared_ptr<std::atomic<Finishing>> m_finishing;
};

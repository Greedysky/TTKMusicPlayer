#ifndef TTKGLOBALSTATIC_H
#define TTKGLOBALSTATIC_H

/***************************************************************************
 * This file is part of the TTK Library Module project
 * Copyright (C) 2015 - 2026 Greedysky Studio

 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.

 * You should have received a copy of the GNU Lesser General Public License along
 * with this program; If not, see <http://www.gnu.org/licenses/>.
 ***************************************************************************/

#include <QtGlobal>
#if QT_VERSION >= QT_VERSION_CHECK(5,1,0)
#  include <QGlobalStatic>
#else
#include <QMutex>
#include <QMutexLocker>
#include "ttkqtglobal.h"

// Qt 4 compatibility implementation of Qt 5 QGlobalStatic
template <typename T>
class TTKGlobalStatic
{
public:
    typedef T Type;
    typedef T *(*Creator)();

    explicit TTKGlobalStatic(Creator creator)
        : creator_(creator)
        , pointer_(nullptr)
        , destroyed_(false)
    {
    }

    ~TTKGlobalStatic()
    {
        Type *p = 0;
        {
            QMutexLocker locker(&mutex_);
            destroyed_ = true;
            p = pointer_;
            pointer_ = nullptr;
        }

        delete p;
    }

    bool exists() const
    {
        QMutexLocker locker(&mutex_);
        return pointer_ != nullptr;
    }

    bool isDestroyed() const
    {
        QMutexLocker locker(&mutex_);
        return destroyed_;
    }

    operator Type *() const
    {
        return instance();
    }

    Type *operator->() const
    {
        Type *p = instance();
        Q_ASSERT(p);
        return p;
    }

    Type &operator*() const
    {
        Type *p = instance();
        Q_ASSERT(p);
        return *p;
    }

private:
    Type *instance() const
    {
        QMutexLocker locker(&mutex_);
        if(destroyed_)
        {
            return nullptr;
        }

        if(!pointer_)
        {
            pointer_ = creator_();
        }
        return pointer_;
    }

private:
    Creator creator_;
    mutable QMutex mutex_;
    mutable Type *pointer_;
    mutable bool destroyed_;

    TTK_DISABLE_COPY(TTKGlobalStatic)

};


#undef Q_GLOBAL_STATIC
#undef Q_GLOBAL_STATIC_WITH_ARGS

#define Q_GLOBAL_STATIC_WITH_ARGS(TYPE, NAME, ARGS) \
    static TYPE *NAME##_qgs_create()                \
    {                                               \
        return new TYPE ARGS;                       \
    }                                               \
    static TTKGlobalStatic<TYPE> NAME(&NAME##_qgs_create); \

#define Q_GLOBAL_STATIC(TYPE, NAME)                 \
    Q_GLOBAL_STATIC_WITH_ARGS(TYPE, NAME, ())

#endif

#endif // TTKGLOBALSTATIC_H

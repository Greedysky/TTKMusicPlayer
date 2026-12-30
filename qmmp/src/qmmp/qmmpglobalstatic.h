/***************************************************************************
 *   Copyright (C) 2021-2026 by Ilya Kotov                                 *
 *   forkotov02@ya.ru                                                      *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.         *
 ***************************************************************************/

#ifndef QMMPGLOBALSTATIC_H
#define QMMPGLOBALSTATIC_H

#include <QtGlobal>
#if QT_VERSION >= QT_VERSION_CHECK(5,1,0)
#  include <QGlobalStatic>
#else
#include <QMutex>
#include <QMutexLocker>

// Qt 4 compatibility implementation of Qt 5 QGlobalStatic
template <typename T>
class QGlobalStatic
{
public:
    typedef T Type;
    typedef T *(*Creator)();

    explicit QGlobalStatic(Creator creator)
        : creator_(creator)
        , pointer_(nullptr)
        , destroyed_(false)
    {
    }

    ~QGlobalStatic()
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

    Q_DISABLE_COPY(QGlobalStatic)
};


#undef Q_GLOBAL_STATIC
#undef Q_GLOBAL_STATIC_WITH_ARGS

#define Q_GLOBAL_STATIC_WITH_ARGS(TYPE, NAME, ARGS) \
    static TYPE *NAME##_qgs_create()                \
    {                                               \
        return new TYPE ARGS;                       \
    }                                               \
    static QGlobalStatic<TYPE> NAME(                \
        &NAME##_qgs_create)

#define Q_GLOBAL_STATIC(TYPE, NAME)                 \
    Q_GLOBAL_STATIC_WITH_ARGS(TYPE, NAME, ())

#endif

#endif

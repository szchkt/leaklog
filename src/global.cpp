/*******************************************************************
 This file is part of Leaklog
 Copyright (C) 2008-2026 Matus & Michal Tomlein

 Leaklog is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public Licence
 as published by the Free Software Foundation; either version 2
 of the Licence, or (at your option) any later version.

 Leaklog is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public Licence for more details.

 You should have received a copy of the GNU General Public Licence
 along with Leaklog; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
********************************************************************/

#include "global.h"
#include "variables.h"
#include "reportdata.h"
#include "records.h"

#include <QApplication>
#include <QSettings>
#include <QSet>
#include <QVariant>
#include <QColor>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QDir>
#include <QDate>
#include <QNetworkRequest>
#include <QPair>
#include <QRegularExpression>
#include <QSqlRecord>
#include <QSqlField>
#include <QSqlError>
#include <QUuid>

#include <cmath>

#ifdef Q_OS_WIN32

int Global::winVersion()
{
    QString version = QSysInfo::productVersion();
    switch (version.split('.').first().toInt()) {
        case 10:
            return 0x00c0;
        case 11:
            return 0x00d0;
    }
    return 0x00f0;
}

#endif

QString Global::escapeString(const QVariant &variant, bool escape_backslash, bool insert_linebreaks)
{
    return escapeString(variant.toString(), escape_backslash, insert_linebreaks);
}

QString Global::escapeString(QString s, bool escape_backslash, bool insert_linebreaks)
{
    if (escape_backslash) s.replace("\\", "\\\\");
    s.replace("&", "&amp;");
    s.replace("\"", "&quot;");
    s.replace("'", "&#039;");
    s.replace("<", "&lt;");
    s.replace(">", "&gt;");
    if (insert_linebreaks) s.replace("\n", "<br>");
    return s;
}

QString Global::formatURL(const QString &string)
{
    QUrl url = QUrl::fromUserInput(string);
    if (url.isValid()) {
        return QString("<a href=\"%1\">%2</a>")
            .arg(escapeString(url.toString()))
            .arg(escapeString(url.host().remove(QRegularExpression("^www\."))));
    }
    return escapeString(string);
}

QString Global::elideRight(const QString &s, int n)
{
    QString result = s.trimmed();
    if (result.length() > n)
        result = result.left(n - 3).trimmed() + "...";
    return result;
}

QString Global::upArrow() { return QString::fromUtf8("\342\206\221"); }

QString Global::downArrow() { return QString::fromUtf8("\342\206\223"); }

QString Global::rightTriangle()
{
    return QString::fromUtf8("\342\226\270");
}

QString Global::degreeSign() { return QString::fromUtf8("\302\260"); }

QString Global::delta() { return QString::fromUtf8("\316\224"); }

QString Global::longMonthName(int month)
{
    switch (month) {
        case 1: return QApplication::translate("DateTime", "January"); break;
        case 2: return QApplication::translate("DateTime", "February"); break;
        case 3: return QApplication::translate("DateTime", "March"); break;
        case 4: return QApplication::translate("DateTime", "April"); break;
        case 5: return QApplication::translate("DateTime", "May"); break;
        case 6: return QApplication::translate("DateTime", "June"); break;
        case 7: return QApplication::translate("DateTime", "July"); break;
        case 8: return QApplication::translate("DateTime", "August"); break;
        case 9: return QApplication::translate("DateTime", "September"); break;
        case 10: return QApplication::translate("DateTime", "October"); break;
        case 11: return QApplication::translate("DateTime", "November"); break;
        case 12: return QApplication::translate("DateTime", "December"); break;
    }
    return QString();
}

QColor Global::textColourForBaseColour(const QColor &c)
{
    if ((((c.red() * 299.0) + (c.green() * 587.0) + (c.blue() * 114.0)) / 1000.0) > 125.0 &&
        (c.red() + c.green() + c.blue()) > 500) {
        return QColor(Qt::black);
    } else {
        return QColor(Qt::white);
    }
}

QString Global::createUUID()
{
    return QUuid::createUuid().toString().mid(1, 36);
}

QString Global::createUUIDv5(const QString &ns, const QString &name)
{
    return QUuid::createUuidV5(QUuid(ns), name).toString().mid(1, 36);
}

QString Global::sourceUUID()
{
    static QString source_uuid;
    if (source_uuid.isEmpty()) {
        QSettings settings("SZCHKT", "Leaklog");
        source_uuid = settings.value("source_uuid").toString();
        if (source_uuid.isEmpty()) {
            source_uuid = createUUID();
            settings.setValue("source_uuid", source_uuid);
        }
    }
    return source_uuid;
}

QString Global::sqlStringForDatabaseType(QString sql, const QSqlDatabase &db)
{
    if (!isDatabaseRemote(db)) {
        sql.replace("SERIAL PRIMARY KEY", "INTEGER PRIMARY KEY AUTOINCREMENT");
    }
    return sql;
}

QString Global::variantTypeToSqlType(int type)
{
    switch (type) {
        case QVariant::Bool:
            return "SMALLINT";
        case QVariant::Int:
        case QVariant::UInt:
            return "INTEGER";
        case QVariant::LongLong:
        case QVariant::ULongLong:
            return "BIGINT";
        case QVariant::Double:
            return "NUMERIC";
        default: break;
    }
    return "TEXT";
}

QString Global::variableTypeToSqlType(const QString &type)
{
    if (type == "float") return "NUMERIC";
    else if (type == "int" || type == "bool") return "INTEGER";
    else if (type == "uuid") return "UUID";
    return "TEXT";
}

MTDictionary Global::getTableFieldNames(const QString &table, const QSqlDatabase &database)
{
    MTDictionary field_names;
    MTSqlQuery query(database);
    query.exec(QString("SELECT * FROM \"%1\"").arg(table));
    QSqlRecord record = query.record();
    for (int i = 0; i < record.count(); ++i) {
        field_names.insert(record.fieldName(i), variantTypeToSqlType(record.field(i).type()));
    }
    return field_names;
}

void Global::copyTable(const QString &table, const QSqlDatabase &from, const QSqlDatabase &to, const QString &filter)
{
    MTSqlQuery select(from);
    if (!select.exec(QString("SELECT * FROM \"%1\"%2").arg(table).arg(QString(filter.isEmpty() ? "" : (" WHERE " + filter)))))
        return;
    QSqlRecord record = select.record();
    if (record.count() && select.next()) {
        QString copy(QString("INSERT INTO \"%1\" (").arg(table));
        MTDictionary field_names = getTableFieldNames(table, to);
        QString field_name;
        for (int i = 0; i < record.count(); ++i) {
            field_name = record.fieldName(i);
            copy.append(i == 0 ? "" : ", ");
            copy.append(QString("\"%1\"").arg(field_name));
            if (!field_names.contains(field_name)) {
                addColumn(field_name + " " + variantTypeToSqlType(record.field(i).type()), table, to);
            }
        }
        copy.append(") VALUES (");
        for (int i = 0; i < record.count(); ++i) {
            copy.append(i == 0 ? ":" : ", :");
            copy.append(record.fieldName(i));
        }
        copy.append(")");
        do {
            MTSqlQuery insert(to);
            insert.prepare(copy);
            for (int i = 0; i < record.count(); ++i) {
                insert.bindValue(":" + record.fieldName(i), select.value(i));
            }
            insert.exec();
        } while (select.next());
    }
}

void Global::addColumn(const QString &column, const QString &table, const QSqlDatabase &database)
{
    if (getTableFieldNames(table, database).contains(column))
        return;

    QString c = column;
    c.remove("PRIMARY KEY");
    QStringList col = c.split(' ', Qt::SkipEmptyParts);
    if (!col.count())
        return;

    col[0] = QString("\"%1\"").arg(col.first());
    if (col.count() < 2)
        col << "TEXT";

    MTSqlQuery add_column(database);
    add_column.exec(QString("ALTER TABLE \"%1\" ADD COLUMN %2").arg(table).arg(col.join(" ")));
}

void Global::renameColumn(const QString &column, const QString &new_name, const QString &table, const QSqlDatabase &database)
{
    if (isDatabaseRemote(database)) {
        MTSqlQuery rename_column(database);
        rename_column.exec(QString("ALTER TABLE \"%1\" RENAME COLUMN \"%2\" TO \"%3\"").arg(table).arg(column).arg(new_name));
    } else {
        MTDictionary all_field_names = getTableFieldNames(table, database);
        QString column_type;
        if (all_field_names.contains(column)) {
            column_type = " " + all_field_names.value(column);
            all_field_names.remove(column);
        }

        QString fields;
        QString field_names = QString("\"%1\"").arg(all_field_names.keys().join("\", \""));
        for (int i = 0; i < all_field_names.count(); ++i) {
            if (i) { fields.append(", "); }
            fields.append(QString("\"%1\" %2").arg(all_field_names.key(i)).arg(all_field_names.value(i)));
        }

        MTSqlQuery query(database);
        query.exec(QString("CREATE TEMPORARY TABLE _tmp (%1, _tmpcol%2)").arg(fields).arg(column_type));
        query.exec(QString("INSERT INTO _tmp SELECT %1, \"%2\" FROM \"%3\"").arg(field_names).arg(column).arg(table));
        query.exec(QString("DROP TABLE \"%1\"").arg(table));
        query.exec(QString("CREATE TABLE \"%1\" (%2, \"%3\"%4)").arg(table).arg(fields).arg(new_name).arg(column_type));
        query.exec(QString("INSERT INTO \"%1\" SELECT %2, _tmpcol FROM _tmp").arg(table).arg(field_names));
        query.exec(QString("DROP TABLE _tmp"));
    }
}

void Global::dropColumn(const QString &column, const QString &table, const QSqlDatabase &database)
{
    if (!getTableFieldNames(table, database).contains(column))
        return;

    if (isDatabaseRemote(database)) {
        MTSqlQuery drop_column(database);
        drop_column.exec(QString("ALTER TABLE \"%1\" DROP COLUMN \"%2\"").arg(table).arg(column));
    } else {
        MTDictionary all_field_names = getTableFieldNames(table, database);
        all_field_names.remove(column);

        QString fields;
        QString field_names = QString("\"%1\"").arg(all_field_names.keys().join("\", \""));
        for (int i = 0; i < all_field_names.count(); ++i) {
            if (i) { fields.append(", "); }
            fields.append(QString("\"%1\" %2").arg(all_field_names.key(i)).arg(all_field_names.value(i)));
        }

        MTSqlQuery query(database);
        query.exec(QString("CREATE TEMPORARY TABLE _tmp (%1)").arg(fields));
        query.exec(QString("INSERT INTO _tmp SELECT %1 FROM \"%2\"").arg(field_names).arg(table));
        query.exec(QString("DROP TABLE \"%1\"").arg(table));
        query.exec(QString("CREATE TABLE \"%1\" (%2)").arg(table).arg(fields));
        query.exec(QString("INSERT INTO \"%1\" SELECT %2 FROM _tmp").arg(table).arg(field_names));
        query.exec(QString("DROP TABLE _tmp"));
    }
}

bool Global::journalInsertion(const QString &table_name, const QString &record_uuid, const QSqlDatabase &database)
{
    return journalInsertion(JournalEntry::tableIDForName(table_name), record_uuid, database);
}

bool Global::journalInsertion(int table_id, const QString &record_uuid, const QSqlDatabase &database)
{
    MTSqlQuery query(database);
    query.prepare("INSERT INTO journal (source_uuid, version, entry_id, operation_id, table_id, record_uuid) VALUES (:source_uuid, :version, (SELECT COALESCE(MAX(entry_id), 0) + 1 FROM journal WHERE source_uuid = :source_uuid), :operation_id, :table_id, :record_uuid)");
    query.bindValue(":source_uuid", sourceUUID());
    query.bindValue(":version", JournalEntry::versionForTableID(table_id));
    query.bindValue(":operation_id", JournalEntry::Insertion);
    query.bindValue(":table_id", table_id);
    query.bindValue(":record_uuid", record_uuid);
    return query.exec();
}

bool Global::journalUpdate(const QString &table_name, const QString &record_uuid, const QString &column_name, const QSqlDatabase &database)
{
    return journalUpdate(JournalEntry::tableIDForName(table_name), record_uuid, JournalEntry::columnIDForName(column_name), database);
}

bool Global::journalUpdate(int table_id, const QString &record_uuid, int column_id, const QSqlDatabase &database)
{
    MTSqlQuery query(database);
    query.prepare("INSERT INTO journal (source_uuid, version, entry_id, operation_id, table_id, record_uuid, column_id) VALUES (:source_uuid, :version, (SELECT COALESCE(MAX(entry_id), 0) + 1 FROM journal WHERE source_uuid = :source_uuid), :operation_id, :table_id, :record_uuid, :column_id)");
    query.bindValue(":source_uuid", sourceUUID());
    query.bindValue(":version", qMax(JournalEntry::versionForTableID(table_id), JournalEntry::versionForColumnID(column_id)));
    query.bindValue(":operation_id", JournalEntry::Update);
    query.bindValue(":table_id", table_id);
    query.bindValue(":record_uuid", record_uuid);
    query.bindValue(":column_id", column_id);
    return query.exec();
}

bool Global::journalDeletion(const QString &table_name, const QString &record_uuid, const QSqlDatabase &database)
{
    return journalDeletion(JournalEntry::tableIDForName(table_name), record_uuid, database);
}

bool Global::journalDeletion(int table_id, const QString &record_uuid, const QSqlDatabase &database)
{
    MTSqlQuery query(database);
    query.prepare("INSERT INTO journal (source_uuid, version, entry_id, operation_id, table_id, record_uuid) VALUES (:source_uuid, :version, (SELECT COALESCE(MAX(entry_id), 0) + 1 FROM journal WHERE source_uuid = :source_uuid), :operation_id, :table_id, :record_uuid)");
    query.bindValue(":source_uuid", sourceUUID());
    query.bindValue(":version", JournalEntry::versionForTableID(table_id));
    query.bindValue(":operation_id", JournalEntry::Deletion);
    query.bindValue(":table_id", table_id);
    query.bindValue(":record_uuid", record_uuid);
    return query.exec();
}

QPair<bool, QDir> Global::backupDirectoryForDatabasePath(const QString &path)
{
    QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5);
    QString backup_path = QString("Backups/%1").arg(QString(hash.toHex()));
    if (dir.mkpath(backup_path) && dir.cd(backup_path)) {
        return QPair<bool, QDir>(true, dir);
    }
    return QPair<bool, QDir>(false, QDir());
}

bool Global::superuserModeEnabled()
{
    QSettings settings("SZCHKT", "Leaklog");
    return settings.value("superuser_mode_enabled", false).toBool();
}

QString Global::currentUser(const QSqlDatabase &database)
{
    QString username = database.userName();
    if (username.isEmpty()) {
        QSettings settings("SZCHKT", "Leaklog");
        username = settings.value("username").toString();
    }
    return username;
}

bool Global::isDatabaseRemote(const QSqlDatabase &database)
{
    return !database.driverName().contains("SQLITE");
}

bool Global::isOwnerPermissionApplicable(const QString &permission)
{
    return (isDatabaseRemote() &&
            (permission.startsWith("edit_") ||
             permission.startsWith("remove_")) &&
            (permission.endsWith("_refrigerant_management") ||
             permission.endsWith("_customer") ||
             permission.endsWith("_circuit") ||
             permission.endsWith("_inspection") ||
             permission.endsWith("_repair")));
}

QString Global::circuitRefrigerantAmountQuery(const QString &return_as)
{
    return "(COALESCE(circuits.refrigerant_amount, 0)"
           " + (SELECT COALESCE(SUM(inspections.refr_add_am), 0)"
           " + COALESCE(SUM(inspections.refr_add_am_recy), 0)"
           " + COALESCE(SUM(inspections.refr_add_am_rege), 0)"
           " - COALESCE(SUM(inspections.refr_reco), 0) FROM inspections"
           " WHERE inspections.circuit_uuid = circuits.uuid AND inspections.inspection_type = 1)) AS " + return_as;
}

QString Global::compareValues(double value1, double value2, double tolerance, const QString &)
{
    if (value1 < value2) {
        return "<span style=\"white-space: nowrap;\"><span style=\"font-weight: bold; " + QString(value2 - value1 > tolerance ? "color: #FF0000; " : "") + "\">" + upArrow() + "</span>&nbsp;%L1</span>";
    } else if (value1 > value2) {
        return "<span style=\"white-space: nowrap;\"><span style=\"font-weight: bold; " + QString(value1 - value2 > tolerance ? "color: #FF0000; " : "") + "\">" + downArrow() + "</span>&nbsp;%L1</span>";
    } else {
        return "<span style=\"white-space: nowrap;\">%L1</span>";
    }
}

Global::CompanyIDFormat Global::companyIDFormat()
{
    static CompanyIDFormat format = CompanyIDFormatNone;
    if (format == CompanyIDFormatNone) {
        QSettings settings("SZCHKT", "Leaklog");
        format = settings.value("lang").toString() == "Polish" ? CompanyIDFormatNIP : CompanyIDFormatDefault;
    }
    return format;
}

QString Global::formatCompanyID(int company_id)
{
    return formatCompanyID(QString::number(company_id));
}

QString Global::formatCompanyID(const QVariant &company_id)
{
    return formatCompanyID(company_id.toString());
}

QString Global::formatCompanyID(const QString &company_id, CompanyIDFormat format)
{
    if (format == CompanyIDFormatNIP) {
        QString id = company_id.rightJustified(9, '0').left(9);
        int check = (id[0].toLatin1() - '0') * 6
                  + (id[1].toLatin1() - '0') * 5
                  + (id[2].toLatin1() - '0') * 7
                  + (id[3].toLatin1() - '0') * 2
                  + (id[4].toLatin1() - '0') * 3
                  + (id[5].toLatin1() - '0') * 4
                  + (id[6].toLatin1() - '0') * 5
                  + (id[7].toLatin1() - '0') * 6
                  + (id[8].toLatin1() - '0') * 7;
        check = (check < 0 ? -check : check) % 11;
        if (check == 10)
            return id;
        return QString("%1%2").arg(id).arg(check);
    }

    return company_id.rightJustified(8, '0');
}

QString Global::toolTipLink(const QString &type, const QString &text, const QString &l1, const QString &l2, const QString &l3, int items)
{
    QString link = "<a onmouseover=\"Tip('";
    QStringList itemlist;
    if (items & ToolTipLinkItemView) {
        itemlist << "<a href=&quot;%1&quot;>" + QApplication::translate("MainWindow", "View") + "</a>";
    }
    if (items & ToolTipLinkItemEdit) {
        itemlist << "<a href=&quot;%1/edit&quot;>" + QApplication::translate("MainWindow", "Edit") + "</a>";
    }
    if (items & ToolTipLinkItemRemove) {
        itemlist << "<a href=&quot;%1/remove&quot;>" + QApplication::translate("MainWindow", "Remove") + "</a>";
    }
    link += itemlist.join(" | ");
    link += "', STICKY, true, CLICKCLOSE, true)\" onmouseout=\"UnTip()\"";
    if (items & ToolTipLinkItemView) {
        link += " href=\"%1\">";
    } else {
        link += " href=\"#\" onclick=\"return false;\">";
    }
    link += text + "</a>";
    QString href; QStringList typelist = type.split("/");
    if (typelist.count() > 0) href.append(typelist.at(0) + ":" + l1);
    if (typelist.count() > 1) href.append("/" + typelist.at(1) + ":" + l2);
    if (typelist.count() > 2) href.append("/" + typelist.at(2) + ":" + l3);
    return link.arg(href);
}

class DatabaseTables
{
public:
    DatabaseTables() {
        dict.insert(DBInfo::tableName(), DBInfo::columns().toString());
        dict.insert(ServiceCompany::tableName(), ServiceCompany::columns().toString());
        dict.insert(BusinessPartner::tableName(), BusinessPartner::columns().toString());
        dict.insert(Customer::tableName(), Customer::columns().toString());
        dict.insert(Person::tableName(), Person::columns().toString());
        dict.insert(Circuit::tableName(), Circuit::columns().toString());
        dict.insert(Compressor::tableName(), Compressor::columns().toString());
        dict.insert(Inspection::tableName(), Inspection::columns().toString());
        dict.insert(InspectionCompressor::tableName(), InspectionCompressor::columns().toString());
        dict.insert(InspectionFile::tableName(), InspectionFile::columns().toString());
        dict.insert(Repair::tableName(), Repair::columns().toString());
        dict.insert(Inspector::tableName(), Inspector::columns().toString());
        dict.insert(VariableRecord::tableName(), VariableRecord::columns().toString());
        dict.insert(Table::tableName(), Table::columns().toString());
        dict.insert(WarningRecord::tableName(), WarningRecord::columns().toString());
        dict.insert(WarningFilter::tableName(), WarningFilter::columns().toString());
        dict.insert(WarningCondition::tableName(), WarningCondition::columns().toString());
        dict.insert(RefrigerantRecord::tableName(), RefrigerantRecord::columns().toString());
        dict.insert(AssemblyRecordType::tableName(), AssemblyRecordType::columns().toString());
        dict.insert(AssemblyRecordItemType::tableName(), AssemblyRecordItemType::columns().toString());
        dict.insert(AssemblyRecordTypeCategory::tableName(), AssemblyRecordTypeCategory::columns().toString());
        dict.insert(AssemblyRecordItemCategory::tableName(), AssemblyRecordItemCategory::columns().toString());
        dict.insert(AssemblyRecordItem::tableName(), AssemblyRecordItem::columns().toString());
        dict.insert(File::tableName(), File::columns().toString());
        dict.insert(CircuitUnitType::tableName(), CircuitUnitType::columns().toString());
        dict.insert(CircuitUnit::tableName(), CircuitUnit::columns().toString());
        dict.insert(Style::tableName(), Style::columns().toString());
        dict.insert(JournalEntry::tableName(), JournalEntry::columns().toString());
    }

    MTDictionary dict;
};

const MTDictionary &Global::databaseTables()
{
    static DatabaseTables dict;
    return dict.dict;
}

class VariableTypes
{
public:
    VariableTypes() {
        dict.insert("int", QApplication::translate("VariableTypes", "Integer"));
        dict.insert("float", QApplication::translate("VariableTypes", "Decimal Number"));
        dict.insert("string", QApplication::translate("VariableTypes", "Short Text"));
        dict.insert("text", QApplication::translate("VariableTypes", "Long Text"));
        dict.insert("bool", QApplication::translate("VariableTypes", "Boolean"));
        dict.insert("group", QApplication::translate("VariableTypes", "Group"));
        dict.insert("uuid", QApplication::translate("VariableTypes", "UUID"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::variableTypes()
{
    static VariableTypes dict;
    return dict.dict;
}

class VariableNames
{
public:
    VariableNames() {
        dict.insert("t_sec", QApplication::translate("VariableNames", "Temperature sec. medium"));
        dict.insert("t_sec_evap_in", QApplication::translate("VariableNames", "evap. in"));
        dict.insert("t_sec_cond_in", QApplication::translate("VariableNames", "cond. in"));
        dict.insert("p_0", QApplication::translate("VariableNames", "Pressure evaporating"));
        dict.insert("p_c", QApplication::translate("VariableNames", "Pressure condensing"));
        dict.insert("t_0", QApplication::translate("VariableNames", "Temperature evaporating"));
        dict.insert("t_c", QApplication::translate("VariableNames", "Temperature condensing"));
        dict.insert("t_ev", QApplication::translate("VariableNames", "Temperature EV"));
        dict.insert("t_evap_out", QApplication::translate("VariableNames", "Temperature evap. out"));
        dict.insert("t_comp_in", QApplication::translate("VariableNames", "Temperature comp. in"));
        dict.insert("t_sc", QApplication::translate("VariableNames", "Subcooling"));
        dict.insert("t_sh", QApplication::translate("VariableNames", "Superheating"));
        dict.insert("t_sh_evap", QApplication::translate("VariableNames", "evap."));
        dict.insert("t_sh_comp", QApplication::translate("VariableNames", "comp."));
        dict.insert("t_comp_out", QApplication::translate("VariableNames", "Temperature discharge"));
        dict.insert("delta_t_evap", QApplication::translate("VariableNames", "%1T (evaporating)").arg(Global::delta()));
        dict.insert("delta_t_c", QApplication::translate("VariableNames", "%1T (condensing)").arg(Global::delta()));
        dict.insert("ep_comp", QApplication::translate("VariableNames", "Comp. el. power input"));
        dict.insert("ec", QApplication::translate("VariableNames", "Electric current"));
        dict.insert("ec_l1", QApplication::translate("VariableNames", "L1"));
        dict.insert("ec_l2", QApplication::translate("VariableNames", "L2"));
        dict.insert("ec_l3", QApplication::translate("VariableNames", "L3"));
        dict.insert("ev", QApplication::translate("VariableNames", "Electric voltage"));
        dict.insert("ev_l1", QApplication::translate("VariableNames", "L1"));
        dict.insert("ev_l2", QApplication::translate("VariableNames", "L2"));
        dict.insert("ev_l3", QApplication::translate("VariableNames", "L3"));
        dict.insert("ppsw", QApplication::translate("VariableNames", "Pneumatic pressure switches"));
        dict.insert("ppsw_hip", QApplication::translate("VariableNames", "HiP"));
        dict.insert("ppsw_lop", QApplication::translate("VariableNames", "LoP"));
        dict.insert("ppsw_diff", QApplication::translate("VariableNames", "Diff"));
        dict.insert("sftsw", QApplication::translate("VariableNames", "Safety switch"));
        dict.insert("risks", QApplication::translate("VariableNames", "Risks"));
        dict.insert("rmds", QApplication::translate("VariableNames", "Remedies"));
        dict.insert("notes", QApplication::translate("VariableNames", "Notes"));
        dict.insert("arno", QApplication::translate("VariableNames", "Assembly record No."));
        dict.insert("ar_type_uuid", QApplication::translate("VariableNames", "Assembly record type"));
        dict.insert("vis_aur_chk", QApplication::translate("VariableNames", "Visual and aural check"));
        dict.insert("corr_def", QApplication::translate("VariableNames", "Corr/Def"));
        dict.insert("noise_vibr", QApplication::translate("VariableNames", "Noise/Vibr"));
        dict.insert("bbl_lvl", QApplication::translate("VariableNames", "Bubble/Level"));
        dict.insert("oil_leak", QApplication::translate("VariableNames", "Oil leak"));
        dict.insert("oil_leak_am", QApplication::translate("VariableNames", "Oil addition"));
        dict.insert("oil_shortage", QApplication::translate("VariableNames", "Oil shortage"));
        dict.insert("noise_vibr_comp", QApplication::translate("VariableNames", "Noise/Vibr"));
        dict.insert("comp_runtime", QApplication::translate("VariableNames", "Compressor run-time"));
        dict.insert("dir_leak_chk", QApplication::translate("VariableNames", "Direct leak check (location)"));
        dict.insert("el_detect", QApplication::translate("VariableNames", "Electronic detection"));
        dict.insert("uv_detect", QApplication::translate("VariableNames", "UV detection"));
        dict.insert("bbl_detect", QApplication::translate("VariableNames", "Bubble detection"));
        dict.insert("refr_add", QApplication::translate("VariableNames", "Refrigerant addition"));
        dict.insert("refr_add_am", QApplication::translate("VariableNames", "New"));
        dict.insert("refr_add_am_recy", QApplication::translate("VariableNames", "Recycled"));
        dict.insert("refr_add_am_rege", QApplication::translate("VariableNames", "Reclaimed"));
        dict.insert("refr_add_per", QApplication::translate("VariableNames", "Annual leakage"));
        dict.insert("refr_reco", QApplication::translate("VariableNames", "Refrigerant recovery"));
        dict.insert("inspector_uuid", QApplication::translate("VariableNames", "Inspector"));
        dict.insert("person_uuid", QApplication::translate("VariableNames", "Contact person"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::variableNames()
{
    static VariableNames dict;
    return dict.dict;
}

class VariableType
{
public:
    VariableType() {
        dict.insert("t_sec_evap_in", "float");
        dict.insert("t_sec_cond_in", "float");
        dict.insert("p_0", "float");
        dict.insert("p_c", "float");
        dict.insert("t_0", "float");
        dict.insert("t_c", "float");
        dict.insert("t_ev", "float");
        dict.insert("t_evap_out", "float");
        dict.insert("t_comp_in", "float");
        dict.insert("t_sc", "float");
        dict.insert("t_sh_evap", "float");
        dict.insert("t_sh_comp", "float");
        dict.insert("t_comp_out", "float");
        dict.insert("delta_t_evap", "float");
        dict.insert("delta_t_c", "float");
        dict.insert("ep_comp", "float");
        dict.insert("ec_l1", "float");
        dict.insert("ec_l2", "float");
        dict.insert("ec_l3", "float");
        dict.insert("ev_l1", "float");
        dict.insert("ev_l2", "float");
        dict.insert("ev_l3", "float");
        dict.insert("ppsw_hip", "float");
        dict.insert("ppsw_lop", "float");
        dict.insert("ppsw_diff", "float");
        dict.insert("sftsw", "float");
        dict.insert("risks", "text");
        dict.insert("rmds", "text");
        dict.insert("notes", "text");
        dict.insert("arno", "string");
        dict.insert("ar_type_uuid", "uuid");
        dict.insert("corr_def", "bool");
        dict.insert("noise_vibr", "bool");
        dict.insert("bbl_lvl", "bool");
        dict.insert("oil_leak", "bool");
        dict.insert("oil_leak_am", "float");
        dict.insert("oil_shortage", "bool");
        dict.insert("noise_vibr_comp", "bool");
        dict.insert("comp_runtime", "float");
        dict.insert("el_detect", "bool");
        dict.insert("uv_detect", "bool");
        dict.insert("bbl_detect", "bool");
        dict.insert("refr_add_am", "float");
        dict.insert("refr_add_am_recy", "float");
        dict.insert("refr_add_am_rege", "float");
        dict.insert("refr_add_per", "float");
        dict.insert("refr_reco", "float");
        dict.insert("inspector_uuid", "uuid");
        dict.insert("person_uuid", "uuid");
    }

    QHash<QString, QString> dict;
};

const QString Global::variableType(const QString &id, bool *ok)
{
    static VariableType types;
    if (ok) *ok = types.dict.contains(id);
    return types.dict.value(id, "string");
}

class FieldsOfApplication
{
public:
    FieldsOfApplication() {
        dict.insert("refrigeration", QApplication::translate("FieldsOfApplication", "Commercial refrigeration"));
        dict.insert("industrial", QApplication::translate("FieldsOfApplication", "Industrial refrigeration"));
        dict.insert("transportation", QApplication::translate("FieldsOfApplication", "Transport refrigeration"));
        dict.insert("airconditioning", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("heatpumps", QApplication::translate("FieldsOfApplication", "Heat pumps"));
        dict.insert("home", QApplication::translate("FieldsOfApplication", "Domestic refrigeration"));
        dict.insert("orc", QApplication::translate("FieldsOfApplication", "ORC"));
        // OBSOLETE
        dict.insert("car", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("commercial", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("agricultural", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("other", QApplication::translate("FieldsOfApplication", "Commercial refrigeration"));
        dict.insert("lowrise", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("highrise", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("institutional", QApplication::translate("FieldsOfApplication", "Air conditioning"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::fieldsOfApplication()
{
    static FieldsOfApplication dict;
    return dict.dict;
}

int Global::fieldOfApplicationToId(const QString &field)
{
    if (field == "refrigeration")
        return FIELD_IDS::COMMERCIAL;
    else if (field == "industrial")
        return FIELD_IDS::INDUSTRIAL;
    else if (field == "transportation")
        return FIELD_IDS::TRANSPORT;
    else if (field == "airconditioning")
        return FIELD_IDS::AC;
    else if (field == "heatpumps")
        return FIELD_IDS::HP;
    else if (field == "home")
        return FIELD_IDS::DOMESTIC;
    else if (field == "orc")
        return FIELD_IDS::ORC;
    // OBSOLETE
    else if (field == "car")
        return FIELD_IDS::AC;
    else if (field == "commercial")
        return FIELD_IDS::AC;
    else if (field == "agricultural")
        return FIELD_IDS::AC;
    else if (field == "other")
        return FIELD_IDS::COMMERCIAL;
    else if (field == "lowrise")
        return FIELD_IDS::AC;
    else if (field == "highrise")
        return FIELD_IDS::AC;
    else if (field == "institutional")
        return FIELD_IDS::AC;
    return 0;
}

QString Global::idToFieldOfApplication(int id)
{
    switch (id) {
        case FIELD_IDS::COMMERCIAL:
            return "refrigeration";
        case FIELD_IDS::INDUSTRIAL:
            return "industrial";
        case FIELD_IDS::TRANSPORT:
            return "transportation";
        case FIELD_IDS::AC:
            return "airconditioning";
        case FIELD_IDS::HP:
            return "heatpumps";
        case FIELD_IDS::DOMESTIC:
            return "home";
        case FIELD_IDS::ORC:
            return "orc";
    }
    return QString();
}

class Oils
{
public:
    Oils() {
        dict.insert("mo", QApplication::translate("Oils", "MO (Mineral oil)"));
        dict.insert("ab", QApplication::translate("Oils", "AB (Alkylbenzene oil)"));
        dict.insert("poe", QApplication::translate("Oils", "POE (Polyolester oil)"));
        dict.insert("pao", QApplication::translate("Oils", "PAO (Polyalphaolefin oil)"));
        dict.insert("pve", QApplication::translate("Oils", "PVE (Polyvinylether oil)"));
        dict.insert("pag", QApplication::translate("Oils", "PAG (Polyglycol oil)"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::oils()
{
    static Oils dict;
    return dict.dict;
}

class AttributeValues
{
public:
    AttributeValues() {
        dict.insert("field", QApplication::translate("FieldsOfApplication", "Field of application"));
        dict.insert("field::refrigeration", QApplication::translate("FieldsOfApplication", "Commercial refrigeration"));
        dict.insert("field::industrial", QApplication::translate("FieldsOfApplication", "Industrial refrigeration"));
        dict.insert("field::transportation", QApplication::translate("FieldsOfApplication", "Transport refrigeration"));
        dict.insert("field::airconditioning", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::heatpumps", QApplication::translate("FieldsOfApplication", "Heat pumps"));
        dict.insert("field::home", QApplication::translate("FieldsOfApplication", "Domestic refrigeration"));
        dict.insert("field::orc", QApplication::translate("FieldsOfApplication", "ORC"));
        dict.insert("oil", QApplication::translate("Oils", "Oil"));
        for (int i = 0; i < Global::oils().count(); ++i)
            dict.insert(QString("oil::%1").arg(Global::oils().key(i)), Global::oils().value(i));
        dict.insert("refrigerant", QApplication::translate("Circuit", "Refrigerant"));
        QStringList list_refrigerants = Global::listRefrigerants();
        for (int i = 0; i < list_refrigerants.count(); ++i)
            dict.insert(QString("refrigerant::%1").arg(list_refrigerants.at(i)), list_refrigerants.at(i));
        // OBSOLETE
        dict.insert("field::car", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::commercial", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::agricultural", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::other", QApplication::translate("FieldsOfApplication", "Refrigeration"));
        dict.insert("field::lowrise", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::highrise", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        dict.insert("field::institutional", QApplication::translate("FieldsOfApplication", "Air conditioning"));
        // --------
    }

    MTDictionary dict;
};

const MTDictionary &Global::attributeValues()
{
    static AttributeValues dict;
    return dict.dict;
}

class Permissions
{
public:
    Permissions() {
        dict.insert("add_service_company", QApplication::translate("Permissions", "Add service company"));
        dict.insert("edit_service_company", QApplication::translate("Permissions", "Edit service company"));
        dict.insert("remove_service_company", QApplication::translate("Permissions", "Remove service company"));
        dict.insert("add_refrigerant_management", QApplication::translate("Permissions", "Add record of refrigerant management"));
        dict.insert("edit_refrigerant_management", QApplication::translate("Permissions", "Edit record of refrigerant management"));
        dict.insert("add_business_partner", QApplication::translate("Permissions", "Add business partner"));
        dict.insert("edit_business_partner", QApplication::translate("Permissions", "Edit business partner"));
        dict.insert("add_customer", QApplication::translate("Permissions", "Add customer"));
        dict.insert("edit_customer", QApplication::translate("Permissions", "Edit customer"));
        dict.insert("remove_customer", QApplication::translate("Permissions", "Remove customer"));
        dict.insert("add_circuit", QApplication::translate("Permissions", "Add circuit"));
        dict.insert("edit_circuit", QApplication::translate("Permissions", "Edit circuit"));
        dict.insert("decommission_circuit", QApplication::translate("Permissions", "Decommission circuit"));
        dict.insert("remove_circuit", QApplication::translate("Permissions", "Remove circuit"));
        dict.insert("add_inspection", QApplication::translate("Permissions", "Add inspection"));
        dict.insert("edit_inspection", QApplication::translate("Permissions", "Edit inspection"));
        dict.insert("remove_inspection", QApplication::translate("Permissions", "Remove inspection"));
        dict.insert("add_repair", QApplication::translate("Permissions", "Add repair"));
        dict.insert("edit_repair", QApplication::translate("Permissions", "Edit repair"));
        dict.insert("remove_repair", QApplication::translate("Permissions", "Remove repair"));
        dict.insert("add_inspector", QApplication::translate("Permissions", "Add inspector"));
        dict.insert("edit_inspector", QApplication::translate("Permissions", "Edit inspector"));
        dict.insert("remove_inspector", QApplication::translate("Permissions", "Remove inspector"));
        dict.insert("add_table", QApplication::translate("Permissions", "Add table"));
        dict.insert("edit_table", QApplication::translate("Permissions", "Edit table"));
        dict.insert("remove_table", QApplication::translate("Permissions", "Remove table"));
        dict.insert("add_variable", QApplication::translate("Permissions", "Add variable"));
        dict.insert("edit_variable", QApplication::translate("Permissions", "Edit variable"));
        dict.insert("remove_variable", QApplication::translate("Permissions", "Remove variable"));
        dict.insert("add_warning", QApplication::translate("Permissions", "Add warning"));
        dict.insert("edit_warning", QApplication::translate("Permissions", "Edit warning"));
        dict.insert("remove_warning", QApplication::translate("Permissions", "Remove warning"));
        dict.insert("import_data", QApplication::translate("Permissions", "Import data"));
        dict.insert("access_assembly_record_acquisition_price", QApplication::translate("Permissions", "Access assembly record acquisition prices"));
        dict.insert("access_assembly_record_list_price", QApplication::translate("Permissions", "Access assembly record list prices"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::permissions()
{
    static Permissions dict;
    return dict.dict;
}

class Countries
{
public:
    Countries() {
        QSettings settings("SZCHKT", "Leaklog");
        QString lang = settings.value("lang").toString();

        dict.insert("", "");
        dict.insert("AT", QApplication::translate("Countries", "Austria"));
        dict.insert("BE", QApplication::translate("Countries", "Belgium"));
        dict.insert("BG", QApplication::translate("Countries", "Bulgaria"));
        dict.insert("CZ", QApplication::translate("Countries", "Czech Republic"));
        dict.insert("HR", QApplication::translate("Countries", "Croatia"));
        dict.insert("CY", QApplication::translate("Countries", "Cyprus"));
        dict.insert("DK", QApplication::translate("Countries", "Denmark"));
        dict.insert("EE", QApplication::translate("Countries", "Estonia"));
        dict.insert("FI", QApplication::translate("Countries", "Finland"));
        dict.insert("FR", QApplication::translate("Countries", "France"));
        dict.insert("DE", QApplication::translate("Countries", "Germany"));
        dict.insert("GR", QApplication::translate("Countries", "Greece"));
        dict.insert("HU", QApplication::translate("Countries", "Hungary"));
        dict.insert("IE", QApplication::translate("Countries", "Ireland"));
        dict.insert("IT", QApplication::translate("Countries", "Italy"));
        dict.insert("LV", QApplication::translate("Countries", "Latvia"));
        dict.insert("LT", QApplication::translate("Countries", "Lithuania"));
        dict.insert("LU", QApplication::translate("Countries", "Luxembourg"));
        dict.insert("MT", QApplication::translate("Countries", "Malta"));
        dict.insert("NL", QApplication::translate("Countries", "Netherlands"));
        dict.insert("PL", QApplication::translate("Countries", "Poland"));
        dict.insert("PT", QApplication::translate("Countries", "Portugal"));
        dict.insert("RO", QApplication::translate("Countries", "Romania"));
        if (lang == "Serbian") {
            dict.insert("RS", QApplication::translate("Countries", "Serbia"));
        }
        dict.insert("SI", QApplication::translate("Countries", "Slovenia"));
        dict.insert("SK", QApplication::translate("Countries", "Slovakia"));
        dict.insert("ES", QApplication::translate("Countries", "Spain"));
        dict.insert("SE", QApplication::translate("Countries", "Sweden"));
        dict.insert("GB", QApplication::translate("Countries", "United Kingdom"));
    }

    MTDictionary dict;
};

const MTDictionary &Global::countries()
{
    static Countries dict;
    return dict.dict;
}

double Global::refrigerantGWP(const QString &refrigerant)
{
    static QMap<QString, double> GWP;
    if (GWP.isEmpty()) {
        GWP.insert("C4F8", 10200); // EU 2024/573, Annex I, Section 2 (assumed cyclic C4F8, PFC-c-318)
        GWP.insert("FK-5-1-12", 0.114); // EU 2024/573, Annex III, Section 1 (perfluoro(2-methyl-3-pentanone))
        GWP.insert("PFC-1102", 4904); // Legacy Leaklog value, refrigerant charge and source unverified
        GWP.insert("R11", 5560); // EU 2024/590, Annex I, Group I
        GWP.insert("R1150", 4); // EU 2024/573, Annex VI
        GWP.insert("R12", 11200); // EU 2024/590, Annex I, Group I
        GWP.insert("R123", 90.4); // EU 2024/590, Annex I, Group VIII
        GWP.insert("R1233zd", 3.88); // EU 2024/573, Annex II, Section 1
        GWP.insert("R1234yf", 0.501); // EU 2024/573, Annex II, Section 1
        GWP.insert("R1234ze", 1.37); // EU 2024/573, Annex II, Section 1
        GWP.insert("R124", 597); // EU 2024/590, Annex I, Group VIII
        GWP.insert("R125", 3500); // EU 2024/573, Annex I, Section 1
        GWP.insert("R1270", 0); // EU 2024/573, Annex VI
        GWP.insert("R13", 16200); // EU 2024/590, Annex I, Group II
        GWP.insert("R1336mzz(E)", 17.9); // EU 2024/573, Annex II, Section 1
        GWP.insert("R1336mzz(Z)", 2.08); // EU 2024/573, Annex II, Section 1
        GWP.insert("R134", 1100); // EU 2024/573, Annex I, Section 1
        GWP.insert("R134a", 1430); // EU 2024/573, Annex I, Section 1
        GWP.insert("R141b", 860); // EU 2024/590, Annex I, Group VIII
        GWP.insert("R143", 353); // EU 2024/573, Annex I, Section 1
        GWP.insert("R143a", 4470); // EU 2024/573, Annex I, Section 1
        GWP.insert("R152", 53); // EU 2024/573, Annex I, Section 1
        GWP.insert("R152a", 124); // EU 2024/573, Annex I, Section 1
        GWP.insert("R161", 12); // EU 2024/573, Annex I, Section 1
        GWP.insert("R170", 0.437); // EU 2024/573, Annex VI
        GWP.insert("R22", 1960); // EU 2024/590, Annex I, Group VIII
        GWP.insert("R227ea", 3220); // EU 2024/573, Annex I, Section 1
        GWP.insert("R23", 14800); // EU 2024/573, Annex I, Section 1
        GWP.insert("R236cb", 1340); // EU 2024/573, Annex I, Section 1
        GWP.insert("R236ea", 1370); // EU 2024/573, Annex I, Section 1
        GWP.insert("R236fa", 9810); // EU 2024/573, Annex I, Section 1
        GWP.insert("R245ca", 693); // EU 2024/573, Annex I, Section 1
        GWP.insert("R245fa", 1030); // EU 2024/573, Annex I, Section 1
        GWP.insert("R290", 0.02); // EU 2024/573, Annex VI
        GWP.insert("R32", 675); // EU 2024/573, Annex I, Section 1
        GWP.insert("R365mfc", 794); // EU 2024/573, Annex I, Section 1
        GWP.insert("R401A", 1130); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R401B", 1220); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R401C", 900); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R402A", 2690); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R402B", 2310); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R403A", 3000); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R403B", 4310); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R404A", 3922); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-404A, rounded)
        GWP.insert("R405A", 5160); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R406", 1920); // EN 378-1:2008+A2:2012, Table E.2 (legacy R-406A)
        GWP.insert("R407A", 2107); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407A, rounded)
        GWP.insert("R407B", 2804); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407B, rounded)
        GWP.insert("R407C", 1774); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407C, rounded)
        GWP.insert("R407D", 1627); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407D, rounded)
        GWP.insert("R407E", 1552); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407E, rounded)
        GWP.insert("R407F", 1825); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407F, rounded)
        GWP.insert("R407H", 1495); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-407H, rounded)
        GWP.insert("R408A", 3020); // EN 378-1:2008/prA1:2008, Table E.2 (legacy)
        GWP.insert("R409A", 1540); // EN 378-1:2008/prA1:2008, Table E.2 (legacy)
        GWP.insert("R409B", 1500); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R41", 92); // EU 2024/573, Annex I, Section 1
        GWP.insert("R410A", 2088); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-410A, rounded)
        GWP.insert("R410B", 2229); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-410B, rounded)
        GWP.insert("R413A", 2095); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-413A, rounded)
        GWP.insert("R414A", 1440); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R414B", 1320); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R416A", 1010); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R417A", 2346); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-417A, rounded)
        GWP.insert("R419A", 2967); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-419A, rounded)
        GWP.insert("R420A", 1430); // EN 378-1:2008+A2:2012, Table E.2 (legacy)
        GWP.insert("R421A", 2631); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-421A, rounded)
        GWP.insert("R421B", 3190); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-421B, rounded)
        GWP.insert("R422A", 3143); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-422A, rounded)
        GWP.insert("R422B", 2526); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-422B, rounded)
        GWP.insert("R422C", 3085); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-422C, rounded)
        GWP.insert("R422D", 2729); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-422D, rounded)
        GWP.insert("R423A", 2280); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-423A, rounded)
        GWP.insert("R424A", 2440); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-424A, rounded)
        GWP.insert("R425A", 1505); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-425A, rounded)
        GWP.insert("R426A", 1508); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-426A, rounded)
        GWP.insert("R427A", 2138); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-427A, rounded)
        GWP.insert("R428A", 3607); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-428A, rounded)
        GWP.insert("R434A", 3245); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-434A, rounded)
        GWP.insert("R437A", 1805); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-437A, rounded)
        GWP.insert("R438", 2264); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-438A, rounded)
        GWP.insert("R438A", 2264); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-438A, rounded)
        GWP.insert("R442A", 1888); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-442A, rounded)
        GWP.insert("R448A", 1386); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-448A, rounded)
        GWP.insert("R449A", 1396); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-449A, rounded)
        GWP.insert("R450A", 601); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-450A, rounded)
        GWP.insert("R452A", 2139); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-452A, rounded)
        GWP.insert("R452B", 697); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-452B, rounded)
        GWP.insert("R454A", 237); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-454A, rounded)
        GWP.insert("R454B", 465); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-454B, rounded)
        GWP.insert("R454C", 146); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-454C, rounded)
        GWP.insert("R455A", 146); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-455A, rounded)
        GWP.insert("R474A", 1); // German Environment Agency, GWP table 4 (Dec 2026), EU 2024/573 column
        GWP.insert("R50", 27.9); // EU 2024/573, Annex VI (methane)
        GWP.insert("R500", 7850); // EN 378-1:2008+A2:2012, Table E.3 (legacy)
        GWP.insert("R501", 3920); // EN 378-1:2008+A2:2012, Table E.3 (legacy)
        GWP.insert("R502", 4510); // EN 378-1:2008+A2:2012, Table E.3 (legacy)
        GWP.insert("R503", 13200); // EN 378-1:2008+A2:2012, Table E.3 (legacy)
        GWP.insert("R507", 3985); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-507A, rounded)
        GWP.insert("R508A", 13336); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-508A, rounded)
        GWP.insert("R508B", 13504); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-508B, rounded)
        GWP.insert("R513A", 629); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-513A, rounded)
        GWP.insert("R514A", 2); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-514A, rounded)
        GWP.insert("R515B", 288); // EU 2024/573, Annex VI calculation (ASHRAE 34 R-515B, rounded)
        GWP.insert("R600a", 0); // EU 2024/573, Annex VI
        GWP.insert("R601a", 0); // EU 2024/573, Annex VI
        GWP.insert("R717", 0); // EU 2024/573, Annex VI
        GWP.insert("R723", 0.4); // EU 2024/573, Annex VI calculation (UBA R-723, 60% ammonia and 40% dimethyl ether)
        GWP.insert("R744", 1); // EU 2024/573, Article 3(1) (CO2 reference gas)
        GWP.insert("SF6", 24300); // EU 2024/573, Annex I, Section 3
    }

    double value = GWP.value(refrigerant, -1);
    if (value < 0) {
        value = 0;
        QList<QVariantMap> user_refrigerants = DBInfo::refrigerants();
        foreach (const QVariantMap &user_refrigerant, user_refrigerants) {
            if (user_refrigerant.value("name").toString() == refrigerant) {
                value = user_refrigerant.value("gwp").toDouble();
                break;
            }
        }
    }

    return value;
}

double Global::CO2Equivalent(const QString &refrigerant, double refrigerant_amount)
{
    return refrigerantGWP(refrigerant) * refrigerant_amount / 1000.0;
}

QStringList Global::listRefrigerants(bool in_store_only, bool include_user_refrigerants)
{
    QStringList refrigerants;
    refrigerants
        << "C4F8"
        << "FK-5-1-12"
        << "PFC-1102"
        << "R11"
        << "R12"
        << "R13"
        << "R22"
        << "R23"
        << "R32"
        << "R41"
        << "R50"
        << "R123"
        << "R124"
        << "R125"
        << "R1270"
        << "R134"
        << "R134a"
        << "R141b"
        << "R143"
        << "R143a"
        << "R152"
        << "R152a"
        << "R161"
        << "R170"
        << "R227ea"
        << "R236cb"
        << "R236ea"
        << "R236fa"
        << "R245ca"
        << "R245fa"
        << "R290"
        << "R365mfc"
        << "R401A"
        << "R401B"
        << "R401C"
        << "R402A"
        << "R402B"
        << "R403A"
        << "R403B"
        << "R404A"
        << "R405A"
        << "R406"
        << "R407A"
        << "R407B"
        << "R407C"
        << "R407D"
        << "R407E"
        << "R407F"
        << "R407H"
        << "R408A"
        << "R409A"
        << "R409B"
        << "R410A"
        << "R410B"
        << "R413A"
        << "R414A"
        << "R414B"
        << "R416A"
        << "R417A"
        << "R419A"
        << "R420A"
        << "R421A"
        << "R421B"
        << "R422A"
        << "R422B"
        << "R422C"
        << "R422D"
        << "R423A"
        << "R424A"
        << "R425A"
        << "R426A"
        << "R427A"
        << "R428A"
        << "R434A"
        << "R437A"
        << "R438"
        << "R442A"
        << "R448A"
        << "R449A"
        << "R450A"
        << "R452A"
        << "R452B"
        << "R454A"
        << "R454B"
        << "R454C"
        << "R455A"
        << "R474A"
        << "R500"
        << "R501"
        << "R502"
        << "R503"
        << "R507"
        << "R508A"
        << "R508B"
        << "R513A"
        << "R514A"
        << "R515B"
        << "R600a"
        << "R601a"
        << "R717"
        << "R723"
        << "R744"
        << "R1150"
        << "R1233zd"
        << "R1234yf"
        << "R1234ze"
        << "R1336mzz(E)"
        << "R1336mzz(Z)"
        << "SF6";

    if (include_user_refrigerants) {
        QList<QVariantMap> user_refrigerants = DBInfo::refrigerants();
        foreach (const QVariantMap &refrigerant, user_refrigerants) {
            const QString name = refrigerant.value("name").toString();
            if (!refrigerants.contains(name))
                refrigerants << name;
        }
    }

    if (in_store_only) {
        QSet<QString> refrigerants_in_store;
        MTSqlQuery query = RefrigerantRecord::query().select("DISTINCT refrigerant");
        query.exec();
        while (query.next()) {
            refrigerants_in_store.insert(query.value(0).toString());
        }
        refrigerants.removeIf([refrigerants_in_store](const QString &refrigerant) {
            return !refrigerants_in_store.contains(refrigerant);
        });
    }

    return refrigerants;
}

QSet<QString> Global::refrigerantSet(bool in_store_only, bool include_user_refrigerants)
{
    QStringList refrigerants = listRefrigerants(in_store_only, include_user_refrigerants);
    return QSet<QString>(refrigerants.begin(), refrigerants.end());
}

MTDictionary Global::listServiceCompanies()
{
    MTDictionary service_companies;
    ServiceCompany::query().each("name", [&service_companies](ServiceCompany &company) {
        service_companies.insert(company.uuid(), company.name());
    });
    return service_companies;
}

MTDictionary Global::listInspectors()
{
    MTDictionary inspectors(true);
    MTSqlQuery query;
    if (query.exec("SELECT uuid, person FROM inspectors")) {
        while (query.next()) {
            inspectors.insert(query.value(0).toString(), query.value(1).toString());
        }
    }
    return inspectors;
}

MTDictionary Global::listOperators(const QString &customer_uuid)
{
    MTDictionary operators(true);
    MTSqlQuery query;
    if (query.exec(QString("SELECT uuid, name FROM persons WHERE customer_uuid = '%1' AND hidden = 0").arg(customer_uuid))) {
        while (query.next()) {
            operators.insert(query.value(0).toString(), query.value(1).toString());
        }
    }
    return operators;
}

MTDictionary Global::listAssemblyRecordItemCategories(bool exclude_predefined)
{
    MTDictionary categories;
    categories.allowDuplicateKeys();
    MTSqlQuery query;
    if (query.exec("SELECT uuid, name FROM assembly_record_item_categories")) {
        while (query.next()) {
            QString uuid = query.value(0).toString();
            if (!exclude_predefined || !AssemblyRecordItemCategory::isPredefined(uuid)) {
                categories.insert(uuid, query.value(1).toString());
            }
        }
    }
    return categories;
}

MTDictionary Global::listAssemblyRecordTypes()
{
    MTDictionary dict(QString(), QObject::tr("No type"));
    dict.allowDuplicateKeys();
    MTSqlQuery query;
    if (query.exec("SELECT uuid, name FROM assembly_record_types")) {
        while (query.next()) {
            QString name = query.value(1).toString().left(40);
            dict.insert(query.value(0).toString(), name);
        }
    }
    return dict;
}

MTDictionary Global::listAllVariables()
{
    MTDictionary dict("", "");
    dict.allowDuplicateKeys();
    Variables variables;
    QString name;
    while (variables.next()) {
        if (variables.parentUUID().isEmpty())
            name = variables.name();
        else
            name = QString("%1: %2")
                   .arg(variables.parentVariable().name())
                   .arg(variables.name());

        dict.insert(variables.id(), name);
    }
    return dict;
}

MTDictionary Global::listDataTypes()
{
    MTDictionary dict;
    dict.insert(QString::number(Global::Integer), QApplication::translate("VariableTypes", "Integer"));
    dict.insert(QString::number(Global::Numeric), QApplication::translate("VariableTypes", "Decimal Number"));
    dict.insert(QString::number(Global::String), QApplication::translate("VariableTypes", "Short Text"));
    dict.insert(QString::number(Global::Text), QApplication::translate("VariableTypes", "Long Text"));
    dict.insert(QString::number(Global::Boolean), QApplication::translate("VariableTypes", "Boolean"));
    return dict;
}

MTDictionary Global::listStyles()
{
    MTDictionary styles(QString(), QObject::tr("Default"));
    styles.allowDuplicateKeys();
    MTSqlQuery query;
    if (query.exec(QString("SELECT uuid, name FROM styles"))) {
        while (query.next()) {
            styles.insert(query.value(0).toString(), query.value(1).toString());
        }
    }
    return styles;
}

QStringList Global::listVariableIds(bool all)
{
    QStringList ids;
    ids << "customer_uuid" << "circuit_uuid" << "inspection_type" << "nominal" << "repair" << "outside_interval";
    if (all)
        ids << "date" << "inspection_type_data" << "uuid" << "customer_uuid" << "circuit_uuid" << "compressor_uuid" << "date_updated" << "updated_by";
    Variables variables;
    while (variables.next()) {
        if (all || variables.type() != "group")
            ids << variables.id();
    }
    return ids;
}

QStringList Global::listSupportedFunctions()
{
    QStringList functions;
    functions << "abs" // (A)       Absolute value of A. If A is negative, returns -A otherwise returns A.
              << "acos" // (A)      Arc-cosine of A. Returns the angle, measured in radians, whose cosine is A.
              << "acosh" // (A)     Same as acos() but for hyperbolic cosine.
              << "asin" // (A)      Arc-sine of A. Returns the angle, measured in radians, whose sine is A.
              << "asinh" // (A)     Same as asin() but for hyperbolic sine.
              << "atan" // (A)      Arc-tangent of (A). Returns the angle, measured in radians, whose tangent is (A).
              << "atan2" // (A,B)   Arc-tangent of A/B. The two main differences to atan() is that it will return the right angle depending on the signs of A and B (atan() can only return values betwen -pi/2 and pi/2), and that the return value of pi/2 and -pi/2 are possible.
              << "atanh" // (A)     Same as atan() but for hyperbolic tangent.
              << "ceil" // (A)      Ceiling of A. Returns the smallest integer greater than A. Rounds up to the next higher integer.
              << "cos" // (A)       Cosine of A. Returns the cosine of the angle A, where A is measured in radians.
              << "cosh" // (A)      Same as cos() but for hyperbolic cosine.
              << "cot" // (A)       Cotangent of A (equivalent to 1/tan(A)).
              << "csc" // (A)       Cosecant of A (equivalent to 1/sin(A)).
              << "exp" // (A)       Exponential of A. Returns the value of e raised to the power A where e is the base of the natural logarithm, i.e. the non-repeating value approximately equal to 2.71828182846.
              << "floor" // (A)     Floor of A. Returns the largest integer less than A. Rounds down to the next lower integer.
              << "if" // (A,B,C)    If int(A) differs from 0, the return value of this function is B, else C. Only the parameter which needs to be evaluated is evaluated, the other parameter is skipped.
              << "int" // (A)       Rounds A to the closest integer. 0.5 is rounded to 1.
              << "log" // (A)       Natural (base e) logarithm of A.
              << "log10" // (A)     Base 10 logarithm of A.
              << "max" // (A,B)     If A>B, the result is A, else B.
              << "min" // (A,B)     If A<B, the result is A, else B.
              << "pow" // (A,B)     Exponentiation (A raised to the power B).
              << "sec" // (A)       Secant of A (equivalent to 1/cos(A)).
              << "sin" // (A)       Sine of A. Returns the sine of the angle A, where A is measured in radians.
              << "sinh" // (A)      Same as sin() but for hyperbolic sine.
              << "sqrt" // (A)      Square root of A. Returns the value whose square is A.
              << "tan" // (A)       Tangent of A. Returns the tangent of the angle A, where A is measured in radians.
              << "tanh"; // (A)     Same as tan() but for hyperbolic tangent.
    return functions;
}

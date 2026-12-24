#pragma once

#include "WindowManager.hpp"
#include "RenderEngine.hpp"
#include <imgui_node_editor.h>
#include <cppsqlx/dataintegrationproject.hpp>
#include <cppsqlx/datasetfactory.hpp>
#include <cppsqlx/databasemetadata.hpp>
#include <cppsqlx/selectquery.hpp>
#include <cppsqlx/task.hpp>

#include <memory>
#include <array>
#include <set>
#include <vector>
#include <map>
#include <string>
#include <filesystem>
#include <thread>
#include <atomic>
#include <mutex>
#include <deque>
#include <functional>
#include <optional>
#include <unordered_set>

namespace ed = ax::NodeEditor;

class Application
{
public:
    Application();
    ~Application();

    enum class LogLevel
    {
        Info,
        Success,
        Warning,
        Error
    };

    struct ConsoleLogEntry
    {
        std::string timestamp;
        LogLevel level;
        std::string message;
    };

    void run();
    void addConsoleLog(const std::string &msg, LogLevel level = LogLevel::Info);

private:
    // =========================================================================
    // 1. STRUCTURES DE DONNÉES ET ÉNUMÉRATIONS INTERNES
    // =========================================================================
    enum class ActiveTab
    {
        Project,
        Search,
        Git,
        Package,
        Settings
    };

    enum class VisualJobStatus
    {
        Idle,
        Running,
        Success,
        Failed
    };

    struct VisualQueryNode
    {
        uintptr_t id;
        std::string datasetName; // Nom du Dataset physique OU nom de la SavedQuery (CTE)
        ImVec2 position;
        bool needsPositionInitialization = true;
        std::string alias;
        std::set<size_t> selectedColumns;
        bool isCTE = false; // Vrai si ce nœud provient d'une SavedQuery utilisée en CTE
    };

    struct JoinCondition
    {
        uintptr_t startPinId = 0;
        uintptr_t endPinId = 0;
        std::string leftFieldName;
        std::string rightFieldName;
        cppsqlx::SQLOperator op = cppsqlx::SQLOperator::Equal;

        std::string toString() const
        {
            return leftFieldName + " " + std::string(cppsqlx::toSQL(op)) + " " + rightFieldName;
        }
    };

    struct VisualQueryLink
    {
        uintptr_t id;
        uintptr_t startPinId;
        uintptr_t endPinId;

        uintptr_t centralNodeId;
        uintptr_t leftPinId;
        uintptr_t rightPinId;

        cppsqlx::JoinType type = cppsqlx::JoinType::INNER;
        std::string leftFieldName;
        std::string rightFieldName;
        cppsqlx::SQLOperator op = cppsqlx::SQLOperator::Equal;

        ImVec2 joinPosition = ImVec2(0.0f, 0.0f);
        bool needsJoinPosInit = false;

        std::vector<JoinCondition> conditions;

        std::string getExpressionString() const
        {
            if (conditions.empty())
            {
                return leftFieldName + " " + std::string(cppsqlx::toSQL(op)) + " " + rightFieldName;
            }

            std::string expr;
            for (size_t i = 0; i < conditions.size(); ++i)
            {
                if (i > 0)
                    expr += " AND ";
                expr += conditions[i].toString();
            }
            return expr;
        }

        bool isSetOperation = false;
        cppsqlx::SetOperator setOp = cppsqlx::SetOperator::UNION_ALL;
    };

    struct VisualQueryPredicate
    {
        uintptr_t id;
        ImVec2 position;
        bool needsPositionInitialization = true;

        uintptr_t inputPinId;
        uintptr_t outputPinId;

        std::string targetColumn;
        cppsqlx::SQLOperator op = cppsqlx::SQLOperator::Equal;
        std::string value;
        uintptr_t connectedSrcPinId = 0;
        bool useParameter = false;
        std::string parameterName;

        // Nouveaux champs pour le mode Expression SQL avancée
        bool isCustomExpression = false;
        std::string customSqlCondition = ""; // Ex: "UPPER(emp.nom) LIKE 'M%' AND emp.actif = true"
    };

    struct VisualProjectionItem
    {
        uintptr_t id = 0;
        std::string alias;
        std::string sqlExpression;
        bool isAggregate = false;
        bool isCustomExpression = false;
        uintptr_t sourceNodeId = 0;
        bool isWindowFunction = false;
    };

    struct SavedQuery
    {
        std::string name;
        std::string description;
        std::string sql;
        nlohmann::json visualState;
        nlohmann::json compiledSelectJson;
        std::vector<cppsqlx::ColumnMetadata> outputSchema;
        std::string folder;
        std::vector<std::string> parameterNames;
    };

    struct WorkflowJobNode
    {
        uintptr_t id;
        std::string taskName;
        ImVec2 position;
        bool needsPositionInitialization = true;

        uintptr_t inputPinId;
        uintptr_t outputPinId;

        VisualJobStatus executionStatus = VisualJobStatus::Idle;
        std::string statusMessage = "";

        int currentStep = 0;
        int totalSteps = 0;
    };

    struct WorkflowJobLink
    {
        uintptr_t id;
        uintptr_t startPinId;
        uintptr_t endPinId;
    };

    struct SavedWorkflow
    {
        std::string name;
        std::string description;
        std::string jsonPreview;
        nlohmann::json visualState;
    };

    struct ProjectHistorySnapshot
    {
        std::optional<cppsqlx::DataIntegrationProject> project;
        std::string projectName;
        std::string projectFilePath;
        std::string selectedGateway;
        std::string selectedContext;
        std::vector<SavedQuery> savedQueries;
        std::vector<cppsqlx::Task> savedTasks;
        std::vector<SavedWorkflow> savedWorkflows;
        nlohmann::json activeQueryState;
        std::string activeQueryName;
        std::string activeQueryDescription;
        nlohmann::json activeWorkflowState;
        std::string activeWorkflowName;
        std::string activeWorkflowDescription;
        bool workflowForEachEnabled = false;
        std::string workflowForEachVariable;
        std::string workflowForEachValues;
        std::string rawSql;
    };

    struct ProjectHistoryEntry
    {
        std::string label;
        ProjectHistorySnapshot before;
        ProjectHistorySnapshot after;
    };

    enum class AppTheme
    {
        DarkModern,
        Light,
        Nord,
        Dracula,
        Gruvbox,
        SolarizedLight,
        HighContrast,
        TokyoNight,
        CatppuccinMocha,
        Monokai
    };

    // =========================================================================
    // 2. MÉTHODES DE RENDU DE L'INTERFACE (UI)
    // =========================================================================
    // Architecture principale
    void renderUI();
    void renderMainDockSpace();
    void handleGlobalShortcuts();
    void formatSqlEditorBuffer();
    void copyCompiledSqlToClipboard();
    void copySqlEditorSelectionToClipboard();
    void syncCompiledSqlToEditor();
    void renderMainMenuBar();
    void renderCustomWindowControls();
    void renderFileMenu();
    void renderEditMenu();
    void renderViewMenu();
    void renderLanguageMenu();
    void renderHelpMenu();
    void renderToolbarConnectionSelectors();
    void renderLeftSidebar();
    void renderActivityBar();
    void renderProjectExplorerTree();
    void renderExplorerProjectSection();
    void renderExplorerPhysicalConnections();
    void renderExplorerLogicalConnections();
    void renderExplorerDatasets();
    void renderExplorerFlowOperators();
    void renderExplorerSavedQueries();
    void renderExplorerQueryRow(int index, int &outDuplicateIdx);
    void assignQueryToFolder(const std::string &queryName, const std::string &folderName);
    bool renderExplorerTreeNode(const char *label);
    void renderExplorerTasks();
    void renderExplorerTaskRow(const cppsqlx::Task &task, std::string &outTaskToDuplicate);
    void duplicateSavedTask(const std::string &taskName);
    void openTaskEditor(const cppsqlx::Task &task);
    void renderExplorerWorkflows();
    void renderExplorerSettingsSection();
    void renderMainContentZone();
    void renderStatusBar();

    // Éditeur visuel de requêtes (Query Designer)
    void renderQueryEditor();
    void renderQueryEditorToolbar();
    void renderSqlPreviewModal();
    void renderSaveQueryModal();
    void renderQueryParameterModal();
    std::vector<cppsqlx::ColumnMetadata> deduceQueryOutputSchema(const std::string &compiledSql);
    nlohmann::json captureVisualQueryState() const;
    void renderQueryCanvas(float canvas_height);
    void renderQueryResultTable(float bottom_zone_height);
    void renderQueryModals();
    void renderJoinModal();
    void renderPredicateModal();
    void renderSimplePredicateEditor(const std::string &modalTargetDisplay);
    void renderAdvancedPredicateEditor();
    void handleCanvasInteraction();
    void renderCanvasDatasetNodes();
    void renderSingleDatasetNode(VisualQueryNode &visualNode);
    void propagateNodeAliasChange(uintptr_t nodeId, const std::string &oldAlias, const std::string &newAlias);
    void renderCanvasFilterNodes();
    void mergeLegacyPredicatesIfNeeded();
    void renderCanvasJoinNodes();
    void handleCanvasActions();
    std::string resolvePinQualifiedName(uintptr_t pinId, const std::string &fallback = "") const;
    const SavedQuery *findSavedQuery(const std::string &queryName) const;
    void renderGraphFieldsPalette(const std::function<void(const std::string &)> &onSelectField, bool showTooltips);

    // Éditeur visuel de workflows (Workflow Designer)
    void renderWorkflowEditor();
    void renderWorkflowToolbar();
    void renderWorkflowCanvas();
    void handlePendingWorkflowDrop(bool &hasPendingDrop, const std::string &taskName, const ImVec2 &mousePos);
    void syncWorkflowNodeStatuses();
    void renderWorkflowNode(WorkflowJobNode &node, float deltaTime);
    void renderWorkflowNodePins(const WorkflowJobNode &node);
    void handleWorkflowCanvasActions();
    void renderWorkflowModals();
    void renderWorkflowJsonModal();
    void renderSaveWorkflowModal();
    void renderRunWorkflowModal();
    nlohmann::json captureWorkflowVisualState() const;

    // Modales globales
    void renderGlobalModals();
    void renderReverseEngineeringModal();
    void renderReverseTablesPanel(cppsqlx::DatabaseMetadata &metaDiscover, float panelHeight);
    void renderReverseStructurePanel(float panelHeight);
    void renderCreateTaskModal();
    void renderTaskStepBuilderPanel(float panelWidth, float panelHeight);
    void renderTaskStepsPreviewPanel(float panelWidth, float panelHeight);
    void renderSaveProjectAsModal();
    void renderOpenProjectModal();
    bool renderProjectDirectoryList(const char *childId, float listHeight, bool allowDoubleClickOpen);
    void renderRenameModals();

    void renderCanvasProjectionNode();
    void renderExpressionEditorModal();
    void renderSqlFunctionsCatalogPane(const std::function<void(const std::string &, bool, bool)> &onSelectFunction);

    void renderConnectionModals();
    void renderPhysicalConnectionModal();
    void renderLogicalConnectionModal();

    void applyTheme(AppTheme theme);
    void renderConsolePanel();
    void renderQueryResultsPanel();
    void renderTaskManagementModals();
    void renderEditTaskStepsModal();
    void renderEditTaskAddStepSection();
    void renderEditTaskStepRow(int index, int &outMoveUp, int &outMoveDown, int &outRemoveIdx, int &outMaintTargetIdx, int &outMaintMode);
    void renderRenameTaskModal();
    void renderDeleteTaskModal();
    void renderQueryInspectAndDeleteModals();
    void renderInspectQueryModal();
    void renderDeleteQueryModal();
    struct SqlCompletionCandidate
    {
        std::string label;  // Texte inséré (ex: "t_employes" ou "matricule")
        std::string detail; // Type ou provenance (ex: "Table", "CTE", "t_employes (varchar)")
        bool isTableOrCte = false;
    };

    struct CteChainStep
    {
        std::string queryName;
        std::string alias;
        bool isRootNode = false;
        int depth = 0;
        const VisualQueryNode *canvasNode = nullptr;
    };

    bool hasActiveDatabaseConnection() const;
    void renderQueryTextEditor();
    void renderQueryTextToolbar(bool hasConnection, bool hasSql);
    void renderSqlAutocomplete(const ImVec2 &textStartPos);
    std::vector<SqlCompletionCandidate> collectSqlAutocompleteCandidates(const std::string &fullText, int cursor, int &outReplaceStart) const;
    void renderSqlAutocompletePopup(const std::vector<SqlCompletionCandidate> &candidates, const ImVec2 &popupPos, int replaceStart, int cursor);
    void executeRawSqlQuery(const std::string &sqlText);

    void openCtePreviewModal(const std::string &cteQueryName);
    void renderCtePreviewModal();
    void renderCtePreviewGraph();
    void renderCtePreviewNodes();
    void renderCtePreviewPredicates();
    void renderCtePreviewLinks();
    void renderCtePreviewProjection();
    void renderCteStackEditor();
    void renderCteStackToolbar(bool hasNodes, bool hasConnection);
    void handleCteStackDragDrop();
    std::vector<CteChainStep> buildCteStackPipeline() const;
    void toggleProjectionColumn(VisualQueryNode &node, size_t colIdx, const std::string &colName);
    void renderCteStackStepCard(int stepIdx, const CteChainStep &step, bool hasConnection, float cardWidth, float leftMargin, float startTopY);
    void renderCteStackFinalProjectionCard(float cardWidth, float leftMargin, float startTopY);

    void renderQueryFolderModals();

    void collectCteDependenciesRecursive(
        const std::string &cteName,
        std::unordered_set<std::string> &visited,
        std::vector<CteChainStep> &outSteps,
        int currentDepth = 0) const;

    // Helpers de compilation modulaire du graphe visuel
    const VisualQueryNode *findVisualNodeById(uintptr_t nodeId) const;
    std::shared_ptr<cppsqlx::Dataset> resolveNodeAsDataset(const VisualQueryNode &node) const;
    std::string buildNodeWhereSql(uintptr_t targetNodeId, const std::string &aliasPrefix) const;

    cppsqlx::SQLExpression buildPredicateComparisonExpr(
        const cppsqlx::SQLExpression &leftExpr,
        cppsqlx::SQLOperator op,
        const cppsqlx::SQLExpression &rightExpr) const;

    cppsqlx::SQLExpression parseLiteralOrStringExpr(const std::string &rawValue) const;

    void registerGraphCtes(cppsqlx::SelectQuery &query) const;
    void compileGraphSelectClause(cppsqlx::SelectQuery &query, bool &outHasAggregate);
    void compileGraphJoins(cppsqlx::SelectQuery &query) const;
    void compileGraphWhereAndGroupBy(
        cppsqlx::SelectQuery &query,
        bool hasAggregate,
        const std::set<uintptr_t> &alreadyEmbeddedNodeIds = {},
        const std::string &unionCteAlias = "");
    std::string queryParameterPlaceholder(const std::string &name);
    std::string compileNamedParametersInExpression(const std::string &expression);

    std::optional<cppsqlx::SelectQuery> buildUnionBranchSelectQuery(
        cppsqlx::SelectQuery &rootQuery,
        const VisualQueryNode &node,
        std::string &outBranchName) const;
    void collectUnionChain(
        std::vector<const VisualQueryNode *> &outNodes,
        std::vector<cppsqlx::SetOperator> &outOps,
        std::set<uintptr_t> &outUnionedIds) const;
    void compileUnionOuterSelect(
        cppsqlx::SelectQuery &query,
        const std::string &unionCteName,
        const VisualQueryNode *firstNode,
        bool &outHasAggregate);
    void compileUnionExternalJoins(
        cppsqlx::SelectQuery &query,
        const std::string &unionCteName,
        std::set<uintptr_t> &unionedNodeIds) const;
    cppsqlx::SelectQuery compileUnionGraphToSelectQuery();

    void restoreVisualNodesFromJson(const nlohmann::json &vState);
    void restoreVisualLinksFromJson(const nlohmann::json &vState);
    void restoreVisualPredicatesFromJson(const nlohmann::json &vState);
    void restoreVisualProjectionsFromJson(const nlohmann::json &vState);

    void renderAiAssistantPanel();
    void sendPromptToOllamaAsync(const std::string &userPrompt);
    std::string buildProjectContextForAi() const;

    // =========================================================================
    // 3. MÉTHODES MÉTIER, COMPILATION ET PERSISTANCE
    // =========================================================================
    // Compilation et exécution SQL
    cppsqlx::SelectQuery compileVisualGraphToSelectQuery();
    std::string compileVisualGraphToSQL();
    bool hasInvalidQueryParameter() const;
    void executeVisualQuery(const std::string &sql, const std::vector<std::string> &parameters = {});

    // Compilation et exécution asynchrone des Workflows
    std::string compileWorkflowToJSON(const std::string &workflowName = "Preview_Workflow");
    void launchWorkflowExecutionAsync(const std::string &logicalConnName, const std::string &envContext);

    // Gestion de projet et restauration des graphes
    nlohmann::json serializeFullProjectToJSON();
    bool saveProjectToFile(const std::string &filePath);
    bool loadProjectFromFile(const std::string &filePath);
    void loadQueryIntoVisualDesigner(const SavedQuery &savedQuery);
    void loadWorkflowIntoVisualDesigner(const SavedWorkflow &savedWorkflow);
    void createNewProject(const std::string &projectName = "Nouveau_Projet");
    ProjectHistorySnapshot captureProjectHistorySnapshot();
    void restoreProjectHistorySnapshot(const ProjectHistorySnapshot &snapshot);
    void recordProjectHistoryAction(const std::string &label, ProjectHistorySnapshot before);
    bool undoProjectHistory();
    bool redoProjectHistory();
    void clearProjectHistory();
    std::string nextUndoLabel() const;
    std::string nextRedoLabel() const;

    // =========================================================================
    // 4. ATTRIBUTS MEMBRES (ÉTAT DE L'APPLICATION)
    // =========================================================================
    // Fenêtrage et contextes graphiques
    std::unique_ptr<WindowManager> m_windowManager;
    std::unique_ptr<RenderEngine> m_renderEngine;
    ed::EditorContext *m_workflowContext = nullptr;
    ed::EditorContext *m_queryContext = nullptr;

    ActiveTab m_currentTab = ActiveTab::Project;
    float m_queryEditorHeight = 300.0f;
    float m_queryVisualHeight = 350.0f;
    bool m_needsQueryCentering = false;
    bool m_needsWorkflowCentering = false;

    // Projet actif et connexions
    std::unique_ptr<cppsqlx::DataIntegrationProject> m_activeProject;
    std::string m_currentProjectName = "Nouveau_Projet";
    std::string m_currentProjectFilePath = "";
    std::string m_selectedGateway = "";
    std::string m_selectedContext = "";

    // Catalogue enregistré dans le projet
    std::vector<SavedQuery> m_savedQueries;
    std::vector<cppsqlx::Task> m_savedTasks;
    std::vector<SavedWorkflow> m_savedWorkflows;
    std::vector<ProjectHistoryEntry> m_projectHistory;
    size_t m_projectHistoryCursor = 0;
    static constexpr size_t kMaxProjectHistoryEntries = 50;
    std::optional<ProjectHistorySnapshot> m_pendingQueryMoveHistory;
    std::optional<ProjectHistorySnapshot> m_pendingWorkflowMoveHistory;

    // État du canevas Query Designer
    std::vector<VisualQueryNode> m_visualQueryNodes;
    std::vector<VisualQueryLink> m_visualQueryLinks;
    std::vector<VisualQueryPredicate> m_visualQueryPredicates;
    std::vector<std::string> m_queryResultHeaders;
    std::vector<std::vector<std::string>> m_queryResultRows;
    std::string m_executionError = "";
    std::string m_compiledSQLPreview = "";
    std::vector<std::string> m_compiledQueryParameterNames;
    std::string m_pendingParameterizedQuerySql;
    std::vector<std::array<char, 256>> m_queryParameterValueBuffers;
    bool m_showQueryParameterModal = false;

    // État du canevas Workflow Designer et exécution parallèle
    std::vector<WorkflowJobNode> m_workflowNodes;
    std::vector<WorkflowJobLink> m_workflowLinks;
    char m_activeWorkflowNameBuf[128] = "Mon_Workflow";
    char m_activeWorkflowDescBuf[512] = "";
    bool m_workflowForEachEnabled = false;
    char m_workflowForEachVariableBuf[128] = "";
    char m_workflowForEachValuesBuf[16384] = "";
    std::string m_compiledWorkflowJson = "";

    struct LiveJobProgress
    {
        int currentStep = 0;
        int totalSteps = 0;
    };

    std::atomic<bool> m_isWorkflowRunning{false};
    std::mutex m_workflowStatusMutex;
    std::map<std::string, VisualJobStatus> m_liveJobStatuses;
    std::map<std::string, std::string> m_liveJobMessages;
    std::map<std::string, LiveJobProgress> m_liveJobProgress;
    std::jthread m_workflowThread;

    // États des modales et formulaires UI
    bool m_showReverseModal = false;
    std::string m_reverseSelectedSchema = "public";
    std::set<std::string> m_reverseCheckedObjects;
    std::string m_reverseSelectedObject = "";
    char m_reverseTableFilterBuf[128] = "";
    std::string m_reverseLastGateway;
    std::string m_reverseLastEnv;
    std::shared_ptr<cppsqlx::Connection> m_reverseModalConn;
    std::vector<std::string> m_cachedSchemas;
    std::vector<std::string> m_cachedTables;
    std::vector<std::string> m_cachedViews;
    std::vector<cppsqlx::ColumnMetadata> m_cachedStructure;

    bool m_showJoinModal = false;
    VisualQueryLink *m_editingJoinLink = nullptr;
    bool m_showPredicateModal = false;
    VisualQueryPredicate *m_editingPredicate = nullptr;

    char m_whereExprFormulaBuf[1024] = "";

    bool m_showSQLPreviewModal = false;
    bool m_showSaveQueryModal = false;
    char m_saveQueryNameBuf[64] = "";
    char m_saveQueryDescBuf[256] = "";

    bool m_showCreateTaskModal = false;
    char m_newTaskNameBuf[128] = "";
    char m_newTaskStepNameBuf[128] = "";
    int m_selectedQueryIndexForTask = -1;
    int m_selectedTargetTypeIndex = 0;
    int m_tableOperationMode = 0;
    bool m_truncateBeforeInsert = false;
    int m_currentStepIndex = 1;
    cppsqlx::Task m_workingTaskContext;

    bool m_showWorkflowJsonModal = false;
    bool m_showSaveWorkflowModal = false;
    char m_saveWorkflowNameBuf[128] = "";
    char m_saveWorkflowDescBuf[256] = "";

    bool m_showRunWorkflowModal = false;
    int m_selectedRunGatewayIndex = 0;
    int m_selectedRunContextIndex = 0;

    bool m_showSaveProjectAsModal = false;
    bool m_showOpenProjectModal = false;
    std::filesystem::path m_browserCurrentDir = std::filesystem::current_path();
    char m_projectFileNameBuf[256] = "mon_projet.json";
    char m_newFolderNameBuf[256] = "";
    bool m_showNewFolderInput = false;

    bool m_showRenameQueryModal = false;
    int m_renamingQueryIndex = -1;
    char m_renameQueryBuf[128] = "";

    bool m_showRenameWorkflowModal = false;
    int m_renamingWorkflowIndex = -1;
    char m_renameWorkflowBuf[128] = "";

    // Projection unifiée (SelectionSet) et Nœud de Transformation
    std::vector<VisualProjectionItem> m_projectionItems;
    bool m_hasProjectionNode = false;
    ImVec2 m_projectionNodePos = ImVec2(650.0f, 120.0f);
    bool m_needsProjectionPosInit = false;

    // États de l'éditeur avancé d'expression SQL
    bool m_showExpressionModal = false;
    int m_editingProjectionIndex = -1; // -1 = nouvelle expression, >= 0 = édition d'un élément existant
    char m_exprAliasBuf[128] = "";
    char m_exprFormulaBuf[1024] = "";
    bool m_exprIsAggregate = false;
    bool m_exprIsWindow = false;

    // Modale : Créer / Éditer une Connexion Physique
    bool m_showPhysConnModal = false;
    bool m_isEditingPhysConn = false;
    std::string m_originalPhysConnName = "";
    char m_physConnNameBuf[128] = "";
    char m_physConnHostBuf[128] = "localhost";
    int m_physConnPort = 5432;
    char m_physConnDbNameBuf[128] = "";
    char m_physConnUserBuf[128] = "";
    char m_physConnPassBuf[128] = "";
    std::string m_physConnTestStatus = "";
    bool m_physConnTestOk = false;

    // Modale : Renommer une Connexion Physique
    bool m_showRenamePhysConnModal = false;
    std::string m_renamingPhysConnOldName = "";
    char m_renamePhysConnBuf[128] = "";

    // Modale : Créer / Éditer une Passerelle Logique (Gateway)
    bool m_showLogConnModal = false;
    bool m_isEditingLogConn = false;
    std::string m_originalLogConnName = "";
    char m_logConnNameBuf[128] = "";
    std::string m_logConnDevTarget = "";
    std::string m_logConnTestTarget = "";
    std::string m_logConnProdTarget = "";

    // Modale : Renommer une Passerelle Logique
    bool m_showRenameLogConnModal = false;
    std::string m_renamingLogConnOldName = "";
    char m_renameLogConnBuf[128] = "";

    int m_physConnSslModeIndex = 2; // 0: disable, 1: allow, 2: prefer (défaut), 3: require, 4: verify-ca, 5: verify-full

    AppTheme m_currentTheme = AppTheme::DarkModern;
    float m_backgroundTransparency = 0.04f;

    // Console de logs en temps réel
    bool m_showConsolePanel = true;
    bool m_consoleAutoScroll = true;
    char m_consoleFilterBuf[128] = "";
    std::mutex m_consoleMutex;
    ImGuiID m_consoleDockId = 0;
    std::deque<ConsoleLogEntry> m_consoleLogs;

    bool m_showQueryResultsPanel = true;
    bool m_focusQueryResultsTab = false;

    bool m_showEditTaskModal = false;
    bool m_showRenameTaskModal = false;
    bool m_showDeleteTaskModal = false;
    std::string m_targetTaskName = "";
    char m_editTaskNameBuf[128] = "";
    using TaskStepUnit = typename std::remove_cvref_t<decltype(std::declval<cppsqlx::Task>().steps())>::mapped_type;
    std::vector<TaskStepUnit> m_editTaskUnits;

    // Gestion contextuelle des Requêtes Enregistrées
    bool m_showInspectQueryModal = false;
    bool m_showDeleteQueryModal = false;
    int m_inspectingQueryIndex = -1;
    int m_deletingQueryIndex = -1;

    std::array<char, 32768> m_rawSqlEditorBuf{};

    // Autocomplétion dans l'éditeur SQL texte
    int m_sqlEditorCursorPos = 0;
    int m_sqlEditorSelectionStart = 0;
    int m_sqlEditorSelectionEnd = 0;
    bool m_showSqlAutocomplete = false;
    int m_sqlAutocompleteSelectedIdx = 0;
    std::string m_sqlPendingInsertion = "";
    int m_sqlReplaceStartPos = 0;
    int m_sqlReplaceEndPos = 0;

    // Aperçu graphique en avant-plan d'une CTE (Drill-down)
    ed::EditorContext *m_ctePreviewContext = nullptr;
    bool m_showCtePreviewModal = false;
    bool m_needsCtePreviewCentering = false;
    std::string m_previewCteName = "";
    std::string m_previewCteSql = "";
    std::vector<VisualQueryNode> m_previewCteNodes;
    std::vector<VisualQueryLink> m_previewCteLinks;
    std::vector<VisualQueryPredicate> m_previewCtePredicates;
    std::vector<VisualProjectionItem> m_previewCteProjections;

    std::string m_pendingCtePreviewName = "";

    bool m_cteStackHorizontal = true;

    // État de l'Assistant IA (Ollama local)
    struct AiChatMessage
    {
        bool isUser = true;
        std::string text;
        std::string extractedSql; // Bloc ```sql ... ``` extrait automatiquement s'il existe
    };

    std::vector<AiChatMessage> m_aiChatHistory;
    std::array<char, 2048> m_aiPromptBuf{};
    std::array<char, 128> m_aiOllamaUrlBuf{"http://localhost:11434/api/chat"};
    std::array<char, 64> m_aiModelNameBuf{"qwen2.5-coder:7b"};
    bool m_aiIncludeSchemaContext = true;
    bool m_aiIncludeActiveSqlContext = true;
    std::atomic<bool> m_isAiThinking{false};
    std::mutex m_aiChatMutex;
    bool m_aiScrollToBottom = false;

    bool m_showAboutModal = false;

    bool m_showCreateQueryFolderModal = false;
    char m_newQueryFolderNameBuf[128] = "";

    bool m_showRenameQueryFolderModal = false;
    std::string m_renamingQueryFolderOldName;
    char m_renameQueryFolderBuf[128] = "";
    int m_designerResultLimit = 100;
};

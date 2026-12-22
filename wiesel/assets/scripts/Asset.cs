namespace WieselEngine
{
    /// <summary>
    /// Base of the asset types a script can hold in a public field and pick in
    /// the inspector. It only carries the asset's id.
    /// </summary>
    public abstract class Asset
    {
        private string handle = "";

        public string Handle
        {
            get { return handle; }
            set { handle = value; }
        }

        public bool IsValid()
        {
            return !string.IsNullOrEmpty(handle);
        }
    }
}
